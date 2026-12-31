// 日迹 · 桌面挂件（分层窗口：始终置顶 / 贴到桌面）
#include "app.h"

using namespace Gdiplus;

/* ======================= 内部状态 ======================= */
// 挂件窗口的定时器（只用 SetTimer，不额外建线程）
enum WidgetTimer : UINT_PTR {
    TIMER_WIDGET_FLASH = 1,    // 淡出结束，移出挂件列表
    TIMER_WIDGET_PENDING = 2,  // 勾选后停留 0.8 秒
    TIMER_WIDGET_MOUSE = 3,    // 鼠标在挂件上时检测 Ctrl 穿透（仅悬停期间运行）
    TIMER_WIDGET_TIP = 4,      // 长文本悬停提示延迟
};

static wstring tw(long long v) { return std::to_wstring(v); }
static bool widget_alive();

static bool g_childAttached = false;      // 当前是否作为桌面层子窗口（SHELLDLL_DefView 下）
static bool g_wLockHidden = false;       // 锁屏/切换会话期间暂停显示与重绘
static int g_widgetDpi = 96;
static int g_widgetW = 0, g_widgetH = 0;  // 当前物理像素尺寸
static const float WDP = 304.f, PADX = 18.f; // 逻辑宽、左右内边距

// 鼠标 / 交互状态
static long long g_wHover = 0;
static bool g_dragging = false, g_dragMoved = false;
static POINT g_dragStartCursor = { 0, 0 };
static int g_dragStartX = 0, g_dragStartY = 0;
static bool g_wPassThrough = false;       // 按住 Ctrl 时的临时鼠标穿透
static bool g_wMousePolling = false;      // TIMER_WIDGET_MOUSE 是否在运行
static long long g_pressedCheckId = 0;    // 在挂件圆圈上按下左键的待办 id（松开时配对，防止穿透切换造成误触）

// 勾选时立即写库；视觉上 pending(0.8s 绿勾划线) → flash(1.2s 更淡) → 淡出移出挂件列表。
// 停留期间再次点击同一圆圈即可撤销（不弹窗），因此约 2 秒内都能反悔。
static long long g_wPendingId = 0;
static long long g_wFlashId = 0;
static int g_wPendingIndex = 0;

// 停留项必须仍然在库里且处于已完成状态；若用户在别处删掉或取消完成，绘制前先清理失效的停留状态。
static const Todo* widget_stay_todo(long long id) {
    if (!id) return nullptr;
    const Todo* t = find_todo(id);
    return (t && t->done) ? t : nullptr;
}
static void widget_prune_stay_state() {
    if (g_wPendingId && !widget_stay_todo(g_wPendingId)) {
        if (widget_alive()) KillTimer(g_widget, TIMER_WIDGET_PENDING);
        g_wPendingId = 0;
    }
    if (g_wFlashId && !widget_stay_todo(g_wFlashId)) {
        if (widget_alive()) KillTimer(g_widget, TIMER_WIDGET_FLASH);
        g_wFlashId = 0;
    }
}

static int g_wScrollTop = 0;              // 当前显示区域第一条在完整列表中的序号
static int g_wScrollMax = 0;              // 可滚动的最大序号（widget_draw 更新）
static int g_wWheelAccum = 0;

struct WRow { long long id; bool doneStyle; bool truncated; int late; wstring text; RF check; RF row; };
static vector<WRow> g_wrows;

// 长文本悬停气泡（独立分层窗口，鼠标穿透，不抢焦点）
static HWND g_wTip = nullptr;
static bool g_wTipShown = false;
static long long g_wTipRowId = 0;
static wstring g_wTipText;

/* ======================= WE 运行状态（节流） ======================= */
static bool g_weRunCache = false;
static ULONGLONG g_weRunAt = 0;
static bool we_running_cached() {
    ULONGLONG now = GetTickCount64();
    if (g_weRunAt == 0 || now - g_weRunAt > 2500) {
        g_weRunCache = we_is_running();
        g_weRunAt = now;
    }
    return g_weRunCache;
}
void invalidate_we_running_cache() { g_weRunAt = 0; }
bool we_running_fresh() { we_running_cached(); return g_weRunCache; }

/* ======================= 桌面宿主查找 ======================= */
// 贴桌面层不再挂到 WorkerW（它位于 SHELLDLL_DefView / 桌面图标之下，鼠标点击会被桌面截走）。
// 改为挂到 SHELLDLL_DefView（桌面图标视图容器）内、置于图标列表上方：
//   普通窗口仍然会盖住它；桌面可见时位于壁纸和桌面图标之上，能正常接收左键/双击/右键/拖动。
static HWND widget_find_desktop_host() {
    HWND prog = FindWindowW(L"Progman", nullptr);
    if (prog) {
        HWND def = FindWindowExW(prog, nullptr, L"SHELLDLL_DefView", nullptr);
        if (def) return def;
    }
    struct Ctx { HWND result; } ctx = { nullptr };
    EnumWindows([](HWND top, LPARAM lp) -> BOOL {
        Ctx* c = (Ctx*)lp;
        HWND def = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr);
        if (def) { c->result = def; return FALSE; }
        return TRUE;
    }, (LPARAM)&ctx);
    return ctx.result;
}

static bool widget_alive() {
    return g_widget && IsWindow(g_widget);
}

// 挂件列表统一排序：到期日早的在前，其次按创建时间，再按 id；绘制和点击定位共用，避免两处口径不一致
static bool todo_less(const Todo* a, const Todo* b) {
    if (a->due != b->due) return a->due < b->due;
    if (a->created != b->created) return a->created < b->created;
    return a->id < b->id;
}

/* ======================= 测量与绘制 ======================= */
static void widget_clamp_pos(int wPx, int hPx) {
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (g_set.widgetX < 0 || g_set.widgetY < 0) {
        g_set.widgetX = wa.right - wPx - (int)lround(24 * (g_widgetDpi / 96.f));
        g_set.widgetY = wa.top + (int)lround(84 * (g_widgetDpi / 96.f));
    }
    if (g_set.widgetX + wPx > wa.right) g_set.widgetX = wa.right - wPx;
    if (g_set.widgetX < wa.left) g_set.widgetX = wa.left;
    if (g_set.widgetY + hPx > wa.bottom) g_set.widgetY = wa.bottom - hPx;
    if (g_set.widgetY < wa.top) g_set.widgetY = wa.top;
}

// 底部提示：常态、溢出滚动和穿透三种状态共用一行，避免在卡片上堆叠控件
static wstring widget_footer_text(int total, int visible, bool overflow) {
    if (g_wPassThrough) return L"Ctrl 穿透中 · 松开恢复操作";
    if (!overflow || total <= 0) return L"双击打开 · 右键菜单 · Ctrl 穿透";
    int remaining = total - (g_wScrollTop + visible);
    if (remaining > 0) return L"还有 " + tw(remaining) + L" 项 · 滚轮查看";
    return L"滚轮向上查看 · 双击打开";
}

// 绘制到 32bpp 预乘 DIB（指针由调用方提供），返回逻辑总高度
static float widget_draw(void* bits, int pxW, int pxH) {
    float s = g_widgetDpi / 96.f;
    const Palette& p = g_pal;
    widget_prune_stay_state();
    const Todo* pendingTodo = widget_stay_todo(g_wPendingId);
    const Todo* flashTodo = widget_stay_todo(g_wFlashId);
    vector<const Todo*> open;
    for (const auto& t : g_todos) if (!t.done && t.due <= g_today) open.push_back(&t);
    std::sort(open.begin(), open.end(), todo_less);
    open.erase(std::remove_if(open.begin(), open.end(), [&](const Todo* t) {
        return (pendingTodo && t->id == pendingTodo->id) || (flashTodo && t->id == flashTodo->id);
    }), open.end());

    float innerW = WDP - PADX * 2;

    struct Item { const Todo* t; bool doneStyle; };
    vector<Item> items;
    for (const Todo* t : open) items.push_back({ t, false });
    // 停留项插回它原来的位置（若序号越界则放到末尾）
    const Todo* special = pendingTodo ? pendingTodo : flashTodo;
    if (special) {
        int at = g_wPendingIndex;
        if (at < 0) at = 0;
        if (at > (int)items.size()) at = (int)items.size();
        items.insert(items.begin() + at, { special, true });
    }

    // 只布局当前滚动窗口内的条目；所有条目仍然参与序号计算，滚轮只移动视口
    const int maxRows = clamp_widget_rows(g_set.widgetRows);
    const int total = (int)items.size();
    g_wScrollMax = std::max(0, total - maxRows);
    if (g_wScrollTop < 0) g_wScrollTop = 0;
    if (g_wScrollTop > g_wScrollMax) g_wScrollTop = g_wScrollMax;
    const bool overflow = total > maxRows;
    const int first = g_wScrollTop;
    const int last = std::min(total, first + maxRows);

    g_wrows.clear();
    float y = 46.f;
    for (int idx = first; idx < last; idx++) {
        const Todo* t = items[idx].t;
        bool doneStyle = items[idx].doneStyle;
        int late = today_days() - days_of_date(t->due);
        float rowH = 40.f;
        WRow r;
        r.id = t->id; r.doneStyle = doneStyle; r.truncated = false; r.late = late; r.text = t->text;
        r.row = { PADX - 6, y, WDP - PADX + 6, y + rowH };
        r.check = { PADX - 4, y + 2, PADX + 32, y + rowH - 2 };
        g_wrows.push_back(r);
        y += rowH;
    }
    const bool empty = items.empty();
    float H = empty ? 46.f + 52.f + 28.f : y + 30.f;
    if (H < 80) H = 80;

    {
        Bitmap bmp(pxW, pxH, pxW * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.ScaleTransform(s, s);
        g.Clear(GC(0x000000, 0));
        // 卡片底；Ctrl 穿透期间改用虚线边框作为状态提示
        fill_round(g, 1.5f, 1.5f, WDP - 3, H - 3, 16, p.card, 255);
        if (g_wPassThrough) stroke_dash_round(g, 1.5f, 1.5f, WDP - 3, H - 3, 16, p.accent, 235, 1.4f);
        else stroke_round(g, 1.5f, 1.5f, WDP - 3, H - 3, 16, p.border, 255, 1.2f);
        // 顶部小把手视觉 + 标题
        txt(g, L"今天 · " + md_text(g_today) + L" " + weekday_short(g_today), g_fonts.bodyB, p.text, PADX, 12, 190, 26, HA_LEFT, VA_MID);
        int nOpen = (int)open.size();
        wstring st;
        unsigned stCol = p.textSoft;
        if (nOpen > 0) st = L"还有 " + tw(nOpen) + L" 项待完成";
        else { st = L"全部完成"; stCol = p.green; }
        txt(g, st, g_fonts.small, stCol, WDP - PADX - 150, 12, 150, 26, HA_RIGHT, VA_MID);

        if (empty) {
            float ecx = WDP / 2.f;
            draw_circle_check(g, ecx - 84, 46.f + 26.f, 11.f, true, p.green, p.green, 0xFFFFFF, 2.0f);
            txt(g, L"今天没有待完成的事", g_fonts.body, p.textSoft, ecx - 66, 46.f, 170, 52, HA_LEFT, VA_MID);
        }
        for (size_t i = 0; i < g_wrows.size(); i++) {
            WRow& r = g_wrows[i];
            const Todo* t = find_todo(r.id);
            if (!t) continue;
            bool hov = (g_wHover == r.id);
            if (hov) {
                fill_round(g, r.row.l, r.row.t + 2, r.row.r - r.row.l, (r.row.b - r.row.t) - 4, 10, p.bg, 235);
            }
            float cy = (r.row.t + r.row.b) / 2;
            if (r.doneStyle) {
                // 停留项：勾选变浅 + 划线；进入 flash 阶段后更淡（颜色向卡片底色混合，不动背景透明度）
                bool isFlash = (g_wFlashId != 0 && r.id == g_wFlashId);
                float fm = isFlash ? 0.45f : 0.f;
                unsigned gcol = mixc(p.green, p.card, fm * 0.55f);
                draw_circle_check(g, PADX + 10, cy, 9.5f, true, gcol, gcol, mixc(0xFFFFFF, p.card, fm * 0.6f), 2.0f);
                float tx = PADX + 32, maxW = innerW - 32;
                unsigned tc0 = mixc(p.text, p.done, 0.42f);
                unsigned tc = mixc(tc0, p.card, fm);
                txt(g, r.text, g_fonts.bodyS, tc, tx, r.row.t, maxW, r.row.b - r.row.t, HA_LEFT, VA_MID);
                float lw = std::min(text_w(g, r.text, g_fonts.bodyS) - 4.f, maxW - 4.f);
                if (lw > 4) {
                    unsigned sc = mixc(mixc(p.done, p.card, 0.15f), p.card, fm * 0.85f);
                    stroke_line(g, tx + 1, cy, tx + 1 + lw, cy, sc, 255, 1.4f);
                }
            } else {
                bool overdue = r.late > 0;
                draw_circle_check(g, PADX + 10, cy, 9.5f, false, hov ? p.green : mixc(p.faint, p.muted, 0.35f), p.green, 0xFFFFFF, 1.7f);
                float tx = PADX + 32, textW = innerW - 32;
                wstring pillTxt;
                float pw = 0;
                if (overdue) {
                    pillTxt = L"已过期 " + tw(r.late) + L" 天";
                    pw = pill_w(g, pillTxt, g_fonts.tiny, 7);
                    textW -= pw + 8;
                }
                float measuredW = text_w(g, r.text, g_fonts.bodyS) - 4.f;
                r.truncated = (measuredW > textW + 0.5f);
                txt(g, r.text, g_fonts.bodyS, p.text, tx, r.row.t, textW, r.row.b - r.row.t, HA_LEFT, VA_MID);
                if (overdue) {
                    float px = tx + std::min(measuredW, textW) + 8;
                    fill_round(g, px, cy - 9.5f, pw, 19, 9.5f, p.dangerSoft);
                    txt(g, pillTxt, g_fonts.tiny, p.danger, px, cy - 9.5f, pw, 19, HA_CENTER, VA_MID);
                }
            }
        }
        // 溢出时右侧一条很细的滚动指示（不占内容区、不加按钮）
        if (overflow && !g_wrows.empty()) {
            float trackX = WDP - 8.5f, trackTop = 48.f;
            float trackH = std::max(24.f, (float)g_wrows.size() * 40.f - 8.f);
            fill_round(g, trackX, trackTop, 2.f, trackH, 1.f, p.faint, 55);
            float visible = (float)g_wrows.size();
            float thumbH = std::max(14.f, trackH * visible / (float)total);
            float frac = g_wScrollMax > 0 ? (float)g_wScrollTop / (float)g_wScrollMax : 0.f;
            float thumbY = trackTop + (trackH - thumbH) * frac;
            fill_round(g, trackX, thumbY, 2.f, thumbH, 1.f, p.accent, 150);
        }
        // 底部一行提示（常态 / 溢出 / 穿透共用）
        float fy = empty ? 46.f + 52.f : y + 3;
        wstring ft = widget_footer_text(total, (int)g_wrows.size(), overflow);
        unsigned ftCol = g_wPassThrough ? p.accentDeep : mixc(p.muted, p.faint, 0.25f);
        txt(g, ft, g_fonts.tiny, ftCol, PADX, fy, innerW, 22, HA_CENTER, VA_MID);
    }
    return H;
}

/* ======================= 长文本悬停气泡 ======================= */
static void widget_tip_hide() {
    if (g_wTip && IsWindow(g_wTip) && g_wTipShown) ShowWindow(g_wTip, SW_HIDE);
    g_wTipShown = false;
    g_wTipRowId = 0;
    g_wTipText.clear();
    if (widget_alive()) KillTimer(g_widget, TIMER_WIDGET_TIP);
}

static void widget_tip_arm(long long rowId, const wstring& text) {
    widget_tip_hide();
    if (!rowId || text.empty() || !widget_alive()) return;
    g_wTipRowId = rowId;
    g_wTipText = text;
    SetTimer(g_widget, TIMER_WIDGET_TIP, 420, nullptr);
}

static void widget_tip_show() {
    if (!widget_alive() || g_wTipText.empty() || g_wPassThrough || g_wLockHidden || !g_set.showWidget) return;
    if (!g_wTip || !IsWindow(g_wTip)) {
        g_wTip = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                                 L"RijiWidgetTipClass", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, g_inst, nullptr);
        if (!g_wTip) return;
    }
    const Palette& p = g_pal;
    const float TIPW = 304.f, PAD = 14.f;
    const float textW = TIPW - PAD * 2.f;
    float s = g_widgetDpi / 96.f;
    int pxW = (int)lround(TIPW * s);
    int maxH = (int)lround(320.f * s);
    HDC screen = GetDC(nullptr);
    HDC mem = screen ? CreateCompatibleDC(screen) : nullptr;
    if (!screen || !mem) {
        if (mem) DeleteDC(mem);
        if (screen) ReleaseDC(nullptr, screen);
        return;
    }
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pxW; bi.bmiHeader.biHeight = -maxH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        DeleteDC(mem);
        ReleaseDC(nullptr, screen);
        return;
    }
    HGDIOBJ old = SelectObject(mem, bmp);
    memset(bits, 0, (size_t)pxW * maxH * 4);
    float tipH = 0;
    {
        Bitmap bmp2(pxW, maxH, pxW * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp2);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.ScaleTransform(s, s);
        float th = text_h(g, g_wTipText, g_fonts.small, textW, true);
        tipH = PAD + th + PAD;
        if (tipH > 320.f) tipH = 320.f;
        fill_round(g, 1.f, 1.f, TIPW - 2.f, tipH - 2.f, 12.f, p.card, 252);
        stroke_round(g, 1.f, 1.f, TIPW - 2.f, tipH - 2.f, 12.f, p.border, 255, 1.f);
        txt(g, g_wTipText, g_fonts.small, p.text, PAD, PAD, textW, tipH - PAD * 2.f, HA_LEFT, VA_TOP, 255, true, true);
    }
    int pxH = (int)lround(tipH * s);
    RECT wr; GetWindowRect(g_widget, &wr);
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int gap = (int)lround(6 * s);
    int x = wr.left;
    int y = wr.bottom + gap;
    if (y + pxH > wa.bottom) y = wr.top - pxH - gap;
    if (x + pxW > wa.right) x = wa.right - pxW;
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    if (y + pxH > wa.bottom) y = std::max((int)wa.top, (int)(wa.bottom - pxH));
    POINT src = { 0, 0 };
    POINT dst = { x, y };
    SIZE sz = { pxW, pxH };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_wTip, screen, &dst, &sz, mem, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    ShowWindow(g_wTip, SW_SHOWNOACTIVATE);
    g_wTipShown = true;
}

/* ======================= 分层窗口更新 ======================= */
// 统一把挂件移动到屏幕坐标 (x,y)；桌面子窗口模式下换算成父窗口客户区坐标
static void widget_move_to(int x, int y) {
    if (!widget_alive()) return;
    POINT pt = { x, y };
    HWND parent = GetParent(g_widget);
    if (parent) MapWindowPoints(HWND_DESKTOP, parent, &pt, 1);
    SetWindowPos(g_widget, nullptr, pt.x, pt.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_set.widgetX = x; g_set.widgetY = y;
}

static void widget_resize_window(int x, int y, int w, int h) {
    if (!widget_alive()) return;
    POINT pt = { x, y };
    HWND parent = GetParent(g_widget);
    if (parent) MapWindowPoints(HWND_DESKTOP, parent, &pt, 1);
    SetWindowPos(g_widget, nullptr, pt.x, pt.y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    g_set.widgetX = x; g_set.widgetY = y;
}

static void widget_paint_layer() {
    if (!widget_alive() || g_wLockHidden) return;
    float s = g_widgetDpi / 96.f;
    int pxW = (int)lround(WDP * s);
    // 先按当前数据推算高度：直接预分配足够大的缓冲，绘制后知道真实 H
    int maxH = (int)lround(680 * s);
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pxW; bi.bmiHeader.biHeight = -maxH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    memset(bits, 0, (size_t)pxW * maxH * 4);
    float H = widget_draw(bits, pxW, maxH);
    int pxH = (int)lround(H * s);
    g_widgetW = pxW; g_widgetH = pxH;
    bool topmost = !g_childAttached;
    int x = g_set.widgetX, y = g_set.widgetY;
    if (topmost) widget_clamp_pos(pxW, pxH);
    // 先按新尺寸摆好窗口（保持左上角）
    widget_resize_window(topmost ? g_set.widgetX : x, topmost ? g_set.widgetY : y, pxW, pxH);
    POINT src = { 0, 0 };
    POINT dst = { g_set.widgetX, g_set.widgetY };
    SIZE sz = { pxW, pxH };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 0, AC_SRC_ALPHA };
    int op = g_set.widgetOpacity; if (op < 40) op = 40; if (op > 100) op = 100;
    blend.SourceConstantAlpha = (BYTE)((op * 255 + 50) / 100);
    if (topmost) UpdateLayeredWindow(g_widget, screen, &dst, &sz, mem, &src, 0, &blend, ULW_ALPHA);
    else UpdateLayeredWindow(g_widget, nullptr, nullptr, &sz, mem, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

/* ======================= 鼠标临时穿透（按住 Ctrl） ======================= */
// 基础扩展样式：置顶/桌面两种层级共用；穿透只在按住 Ctrl 且鼠标位于挂件上时临时加上 WS_EX_TRANSPARENT。
static LONG_PTR widget_base_exstyle(bool topmost) {
    LONG_PTR ex = WS_EX_LAYERED | WS_EX_NOACTIVATE;
    if (topmost) ex |= WS_EX_TOPMOST | WS_EX_TOOLWINDOW;
    if (g_wPassThrough) ex |= WS_EX_TRANSPARENT;
    return ex;
}

static void widget_stop_mouse_poll() {
    if (widget_alive()) KillTimer(g_widget, TIMER_WIDGET_MOUSE);
    g_wMousePolling = false;
}
static void widget_start_mouse_poll() {
    if (!widget_alive() || g_wLockHidden || !g_set.showWidget) return;
    if (!g_wMousePolling) {
        SetTimer(g_widget, TIMER_WIDGET_MOUSE, 40, nullptr);
        g_wMousePolling = true;
    }
}
static void widget_sync_passthrough_style() {
    if (!widget_alive()) return;
    LONG_PTR ex = GetWindowLongPtrW(g_widget, GWL_EXSTYLE);
    if (g_wPassThrough) ex |= WS_EX_TRANSPARENT;
    else ex &= ~WS_EX_TRANSPARENT;
    SetWindowLongPtrW(g_widget, GWL_EXSTYLE, ex);
    // 扩展样式有缓存，通知系统重新计算命中测试
    SetWindowPos(g_widget, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}
static void widget_reset_passthrough() {
    g_wPassThrough = false;
    widget_sync_passthrough_style();
}
static void widget_set_passthrough(bool on) {
    if (!widget_alive()) { g_wPassThrough = false; return; }
    if (g_wPassThrough == on) { widget_sync_passthrough_style(); return; }
    g_wPassThrough = on;
    widget_sync_passthrough_style();
    if (g_set.showWidget && !g_wLockHidden) widget_paint_layer();
}

// 隐藏 / 锁屏 / 销毁时统一收尾：停掉所有挂件定时器、退出穿透、取消拖动与提示，不修改用户持久化设置。
static void widget_reset_transient() {
    if (widget_alive()) {
        KillTimer(g_widget, TIMER_WIDGET_FLASH);
        KillTimer(g_widget, TIMER_WIDGET_PENDING);
        KillTimer(g_widget, TIMER_WIDGET_MOUSE);
        KillTimer(g_widget, TIMER_WIDGET_TIP);
    }
    g_wMousePolling = false;
    g_wPendingId = 0; g_wFlashId = 0;
    g_wHover = 0;
    g_wWheelAccum = 0;
    g_wPassThrough = false;
    g_pressedCheckId = 0;
    widget_sync_passthrough_style();
    if (g_dragging) {
        if (widget_alive() && GetCapture() == g_widget) ReleaseCapture();
        g_dragging = false; g_dragMoved = false;
    }
    if (g_wTip && IsWindow(g_wTip) && g_wTipShown) ShowWindow(g_wTip, SW_HIDE);
    g_wTipShown = false;
    g_wTipRowId = 0;
    g_wTipText.clear();
}

/* ======================= 层级切换 ======================= */
static bool widget_want_desktop() {
    return g_set.widgetLevel == 1 && g_set.wpCoexist;
}

static bool attach_desktop(HWND host) {
    if (!widget_alive() || !host) return false;
    // 平时不带 WS_EX_TRANSPARENT（否则鼠标会穿透到桌面），只在按住 Ctrl 时由穿透逻辑临时加上；
    // 同时去掉 TOPMOST/TOOLWINDOW，作为普通桌面子窗口待在 SHELLDLL_DefView 里。
    LONG_PTR style = GetWindowLongPtrW(g_widget, GWL_STYLE);
    style &= ~WS_POPUP;
    style |= WS_CHILD | WS_CLIPSIBLINGS;
    SetWindowLongPtrW(g_widget, GWL_STYLE, style);
    SetWindowLongPtrW(g_widget, GWL_EXSTYLE, widget_base_exstyle(false));
    SetParent(g_widget, host);
    if (GetParent(g_widget) != host) return false;
    g_childAttached = true;
    SetWindowPos(g_widget, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    return true;
}

static void attach_topmost() {
    LONG_PTR style = GetWindowLongPtrW(g_widget, GWL_STYLE);
    style &= ~WS_CHILD;
    style |= WS_POPUP;
    SetWindowLongPtrW(g_widget, GWL_STYLE, style);
    SetWindowLongPtrW(g_widget, GWL_EXSTYLE, widget_base_exstyle(true));
    if (g_childAttached) {
        SetParent(g_widget, nullptr);
        g_childAttached = false;
    }
}

static void widget_attach_and_paint(bool desktop, int wPx, int hPx) {
    if (desktop) {
        HWND host = widget_find_desktop_host();
        bool ok = host && ((g_childAttached && GetParent(g_widget) == host) || attach_desktop(host));
        if (ok) {
            widget_resize_window(g_set.widgetX, g_set.widgetY, wPx, hPx);
            // 确保位于桌面图标列表（SysListView32）之上，避免 Explorer 重绘时把它压回图标下面
            SetWindowPos(g_widget, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            widget_paint_layer();
            ShowWindow(g_widget, SW_SHOWNA);
            return;
        }
    }
    attach_topmost();
    widget_resize_window(g_set.widgetX, g_set.widgetY, wPx, hPx);
    SetWindowPos(g_widget, HWND_TOPMOST, g_set.widgetX, g_set.widgetY, wPx, hPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    widget_paint_layer();
}

static void widget_select_level() {
    if (!widget_alive()) return;
    // 切换层级前退出临时交互，避免把已失效的穿透样式/定时器带进新的宿主窗口
    widget_tip_hide();
    widget_stop_mouse_poll();
    widget_reset_passthrough();
    bool wantDesk = widget_want_desktop() && g_set.showWidget;
    HWND targetW = wantDesk ? widget_find_desktop_host() : nullptr;
    bool desktop = wantDesk && targetW != nullptr;
    float s = g_widgetDpi / 96.f;
    // 先算尺寸：按当前数据测量
    int pxW = (int)lround(WDP * s);
    int estH = (int)lround(680 * s);
    void* dummyBits = nullptr;
    HDC screen = GetDC(nullptr);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = pxW; bi.bmiHeader.biHeight = -estH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HBITMAP tb = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &dummyBits, nullptr, 0);
    // 复用一个临时位图测算高度（widget_draw 会绘图，浪费但只在切换层级时发生）
    if (dummyBits) { memset(dummyBits, 0, (size_t)pxW * estH * 4); }
    float H = widget_draw(dummyBits, pxW, estH);
    if (tb) DeleteObject(tb);
    ReleaseDC(nullptr, screen);
    int pxH = (int)lround(H * s);
    g_widgetW = pxW; g_widgetH = pxH;
    if (desktop) {
        if (g_set.widgetX < 0 || g_set.widgetY < 0) { RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0); g_set.widgetX = wa.right - pxW - (int)lround(24 * s); g_set.widgetY = wa.top + (int)lround(84 * s); }
        widget_clamp_pos(pxW, pxH);
        widget_attach_and_paint(true, pxW, pxH);
    } else {
        widget_clamp_pos(pxW, pxH);
        widget_attach_and_paint(false, pxW, pxH);
    }
    if (g_set.showWidget && widget_alive()) ShowWindow(g_widget, SW_SHOWNA);
}

/* ======================= 对外接口 ======================= */
void widget_refresh() {
    if (!widget_alive() || !g_set.showWidget || g_wLockHidden) return;
    widget_tip_hide();
    widget_paint_layer();
}
void widget_opacity_changed() {
    if (!widget_alive() || !g_set.showWidget || g_wLockHidden) return;
    widget_paint_layer();
}
void widget_rows_changed() {
    if (!widget_alive() || !g_set.showWidget || g_wLockHidden) return;
    widget_tip_hide();
    widget_paint_layer();
}
void widget_apply_level() {
    if (!widget_alive()) return;
    if (!g_set.showWidget || g_wLockHidden) return;
    widget_select_level();
    if (g_main && widget_want_desktop()) {
        SetTimer(g_main, TIMER_LAYER, 1200, nullptr);
    } else if (g_main) {
        KillTimer(g_main, TIMER_LAYER);
    }
}
void widget_relayer_tick() {
    if (g_wLockHidden || !g_set.showWidget) return;
    // Explorer 重启/桌面宿主重建时子窗口可能已被销毁：自动重建
    if (!widget_alive()) {
        g_widget = nullptr;
        g_childAttached = false;
        widget_create();
        return;
    }
    bool wantDesk = widget_want_desktop();
    if (wantDesk) {
        HWND host = widget_find_desktop_host();
        if (!host) {
            // 桌面层暂时不存在（如壁纸引擎正在切换），先在置顶层等待，稍后再试
            if (!g_childAttached) return;
            widget_select_level();
            return;
        }
        if (!g_childAttached || GetParent(g_widget) != host) {
            widget_select_level(); // 壁纸引擎/Explorer 重建了桌面层：重新贴合
            return;
        }
        // 保持在 SHELLDLL_DefView 子窗口最上层（桌面图标之上）
        if (GetWindow(g_widget, GW_HWNDPREV) != nullptr) {
            SetWindowPos(g_widget, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        if (!IsWindowVisible(g_widget)) ShowWindow(g_widget, SW_SHOWNA);
    } else if (g_childAttached) {
        widget_select_level();
    }
}
void widget_set_visible(bool show) {
    if (show) {
        if (!widget_alive()) {
            g_widget = nullptr;
            g_childAttached = false;
            widget_create();
            return;
        }
        if (g_wLockHidden) return;
        widget_apply_level();
    } else {
        if (g_main) KillTimer(g_main, TIMER_LAYER);
        widget_reset_transient();
        g_wScrollTop = 0;
        if (widget_alive()) ShowWindow(g_widget, SW_HIDE);
    }
}
void widget_destroy() {
    if (g_main) KillTimer(g_main, TIMER_LAYER);
    widget_reset_transient();
    if (g_wTip && IsWindow(g_wTip)) DestroyWindow(g_wTip);
    g_wTip = nullptr;
    g_wTipShown = false;
    if (widget_alive()) DestroyWindow(g_widget);
    g_widget = nullptr;
    g_childAttached = false;
}

// 主窗口切到「壁纸取色」时：临时隐藏主窗与挂件，取色后恢复
void widget_hide_for_pick() {
    if (!g_main) return;
    // 暂停桌面层级自检定时器，避免取色截图期间把挂件重新显示出来
    KillTimer(g_main, TIMER_LAYER);
    if (g_set.showWidget && widget_alive()) {
        widget_reset_transient();
        ShowWindow(g_widget, SW_HIDE);
    }
    ShowWindow(g_main, SW_HIDE);
}
void widget_restore_after_pick() {
    if (!g_main) return;
    ShowWindow(g_main, SW_SHOW);
    SetForegroundWindow(g_main);
    if (g_set.showWidget) widget_set_visible(true);
}

// 锁屏/切换会话隐私保护：只隐藏窗口，不修改用户的 showWidget 设置；解锁后按原样恢复
void widget_hide_for_lock() {
    g_wLockHidden = true;
    if (g_main) KillTimer(g_main, TIMER_LAYER);
    widget_reset_transient();
    if (widget_alive()) ShowWindow(g_widget, SW_HIDE);
}
void widget_restore_after_lock() {
    if (!g_wLockHidden) return;
    g_wLockHidden = false;
    if (!g_set.showWidget) return;
    widget_set_visible(true);
}

/* ======================= 右键菜单 ======================= */
static void widget_menu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"打开主界面");
    SetMenuDefaultItem(menu, 1, FALSE);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (g_set.widgetLevel == 0) AppendMenuW(menu, MF_STRING | MF_CHECKED, 2, L"固定在所有窗口上方");
    else AppendMenuW(menu, MF_STRING, 2, L"固定在所有窗口上方");
    if (g_set.widgetLevel == 1) AppendMenuW(menu, MF_STRING | MF_CHECKED, 3, L"贴到桌面（像壁纸一样）");
    else AppendMenuW(menu, MF_STRING, 3, L"贴到桌面（像壁纸一样）");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (g_set.widgetLocked ? MF_CHECKED : 0), 10, L"锁定位置");
    AppendMenuW(menu, MF_STRING, 11, L"重置到右上角");
    if (g_set.wpControl) {
        // 壁纸控制（默认开启）：调用 Wallpaper Engine 官方命令行，不常驻任何进程
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 7, L"暂停动态壁纸");
        AppendMenuW(menu, MF_STRING, 8, L"继续动态壁纸");
        AppendMenuW(menu, MF_STRING, 9, L"下一张壁纸");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 4, L"隐藏挂件");
    AppendMenuW(menu, MF_STRING, 5, L"设置…");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, 6, L"退出日迹");
    POINT pt; GetCursorPos(&pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g_widget, nullptr);
    DestroyMenu(menu);
    switch (cmd) {
    case 1: PostMessageW(g_main, WM_RIJI_SHOW, 0, 0); break;
    case 2:
        g_set.widgetLevel = 0;
        save_setting(L"widget_level", L"0");
        widget_apply_level();
        if (g_main) { InvalidateRect(g_main, nullptr, FALSE); show_toast(L"挂件已切换为「始终置顶」"); }
        break;
    case 3:
        g_set.widgetLevel = 1;
        save_setting(L"widget_level", L"1");
        widget_apply_level();
        if (g_main) { InvalidateRect(g_main, nullptr, FALSE); show_toast(g_set.wpCoexist ? L"挂件已切换为「贴到桌面」" : L"已设为「贴到桌面」：还需在 设置 → 壁纸联动 里打开「桌面共处」"); }
        break;
    case 4:
        g_set.showWidget = false;
        save_setting(L"show_widget", L"0");
        widget_set_visible(false);
        if (g_main) InvalidateRect(g_main, nullptr, FALSE);
        break;
    case 5:
        if (g_main) {
            g_page = PAGE_SETTINGS;
            InvalidateRect(g_main, nullptr, FALSE);
            PostMessageW(g_main, WM_RIJI_SHOW, 0, 0);
        }
        break;
    case 6:
        PostMessageW(g_main, WM_COMMAND, IDM_EXIT, 0);
        break;
    case 7: case 8: case 9: {
        const wchar_t* cmds[3] = { L"pause", L"play", L"nextWallpaper" };
        start_wallpaper_control(cmds[cmd - 7]);
        break;
    }
    case 10:
        g_set.widgetLocked = !g_set.widgetLocked;
        save_setting(L"widget_locked", g_set.widgetLocked ? L"1" : L"0");
        break;
    case 11:
        // 重置回默认右上角；锁定状态下也允许（属于显式菜单操作）
        widget_tip_hide();
        g_set.widgetX = -1;
        g_set.widgetY = -1;
        if (g_widgetW > 0 && g_widgetH > 0) widget_clamp_pos(g_widgetW, g_widgetH);
        save_setting(L"widget_x", tw(g_set.widgetX));
        save_setting(L"widget_y", tw(g_set.widgetY));
        if (g_set.showWidget && !g_wLockHidden) widget_paint_layer();
        break;
    }
}

/* ======================= 鼠标轮询 / 完成撤销 ======================= */
static bool widget_cursor_inside() {
    if (!widget_alive()) return false;
    POINT pt;
    if (!GetCursorPos(&pt)) return false;
    RECT wr;
    if (!GetWindowRect(g_widget, &wr)) return false;
    return PtInRect(&wr, pt) != FALSE;
}

// 只在鼠标位于挂件上时启用 40ms 轮询：
//   - 先按 Ctrl 再移入：WM_MOUSEMOVE 会立即调用本函数
//   - 先移入再按 Ctrl：轮询检测到后进入穿透
//   - 穿透后系统不再派发鼠标消息，靠轮询判断 Ctrl 松开或鼠标移出
static void widget_poll_mouse() {
    if (!widget_alive() || g_wLockHidden || !g_set.showWidget) { widget_stop_mouse_poll(); return; }
    if (g_dragging) {
        if (g_wPassThrough) widget_set_passthrough(false);
        return;
    }
    const bool inside = widget_cursor_inside();
    const bool ctrl = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    if (!g_wPassThrough) {
        if (inside && ctrl) {
            widget_tip_hide();
            g_wHover = 0;
            widget_set_passthrough(true);
            widget_start_mouse_poll();
        } else if (!inside) {
            widget_stop_mouse_poll();
        }
        return;
    }
    if (!inside || !ctrl) {
        widget_set_passthrough(false);
        if (!inside) widget_stop_mouse_poll();
        else widget_start_mouse_poll();
    }
}

// 停留期（pending / flash）再次点击同一圆圈：撤销完成，恢复为未完成，不弹窗
static void widget_undo_completed(long long id) {
    if (!widget_alive() || (id != g_wPendingId && id != g_wFlashId)) return;
    if (id == g_wPendingId) {
        KillTimer(g_widget, TIMER_WIDGET_PENDING);
        g_wPendingId = 0;
    }
    if (id == g_wFlashId) {
        KillTimer(g_widget, TIMER_WIDGET_FLASH);
        g_wFlashId = 0;
    }
    db_set_todo_done(id, false);
    widget_tip_hide();
    widget_paint_layer();
    if (g_main) InvalidateRect(g_main, nullptr, FALSE);
}

// 勾选完成：先写入数据库并计入 pending，item 在挂件上停留约 2 秒后淡出；期间可撤销
static void widget_complete_todo(HWND h, long long id, int index) {
    // 上一个尚未结束的停留直接结束（数据库里它已经是完成状态）
    KillTimer(h, TIMER_WIDGET_PENDING);
    KillTimer(h, TIMER_WIDGET_FLASH);
    g_wPendingId = 0;
    g_wFlashId = 0;
    db_set_todo_done(id, true);
    g_wPendingIndex = index;
    g_wPendingId = id;
    g_wHover = 0;
    SetTimer(h, TIMER_WIDGET_PENDING, 800, nullptr);
    widget_tip_hide();
    widget_paint_layer();
    if (g_main) InvalidateRect(g_main, nullptr, FALSE);
}

/* ======================= 挂件窗口过程 ======================= */
LRESULT CALLBACK WidgetWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: {
        if (g_wPassThrough) return 0;
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float s = g_widgetDpi / 96.f, mx = pt.x / s, my = pt.y / s;
        if (g_dragging) {
            POINT cur; GetCursorPos(&cur);
            int dx = cur.x - g_dragStartCursor.x, dy = cur.y - g_dragStartCursor.y;
            if (abs(dx) + abs(dy) > 3) g_dragMoved = true;
            if (g_dragMoved) {
                RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
                int nx = g_dragStartX + dx, ny = g_dragStartY + dy;
                if (nx + g_widgetW > wa.right) nx = wa.right - g_widgetW;
                if (nx < wa.left) nx = wa.left;
                if (ny + g_widgetH > wa.bottom) ny = wa.bottom - g_widgetH;
                if (ny < wa.top) ny = wa.top;
                widget_move_to(nx, ny);
            }
            return 0;
        }
        // 鼠标一进入挂件就开始轮询（开销很小：仅悬停期间每 40ms 两次系统查询）
        widget_start_mouse_poll();
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
            widget_poll_mouse();
            return 0;
        }
        long long newHover = 0;
        const WRow* hitRow = nullptr;
        for (const auto& r : g_wrows) if (rf_has(r.row, mx, my)) { hitRow = &r; newHover = r.id; break; }
        if (newHover != g_wHover) {
            g_wHover = newHover;
            if (hitRow && hitRow->truncated && !hitRow->doneStyle) widget_tip_arm(hitRow->id, hitRow->text);
            else widget_tip_hide();
            if (g_set.showWidget) widget_paint_layer();
        }
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        // 穿透状态下系统也会发 LEAVE，但轮询还要继续用来检测 Ctrl 松开/鼠标移出
        if (!g_dragging && !g_wPassThrough) {
            widget_stop_mouse_poll();
            widget_tip_hide();
            g_pressedCheckId = 0;
            if (g_wHover != 0) { g_wHover = 0; if (g_set.showWidget) widget_paint_layer(); }
        }
        return 0;
    case WM_MOUSEWHEEL: {
        if (g_wPassThrough || g_wScrollMax <= 0) return 0;
        g_wWheelAccum += GET_WHEEL_DELTA_WPARAM(wp);
        int step = 0;
        while (g_wWheelAccum >= WHEEL_DELTA) { g_wWheelAccum -= WHEEL_DELTA; step--; }
        while (g_wWheelAccum <= -WHEEL_DELTA) { g_wWheelAccum += WHEEL_DELTA; step++; }
        if (step != 0) {
            int ns = g_wScrollTop + step;
            if (ns < 0) ns = 0;
            if (ns > g_wScrollMax) ns = g_wScrollMax;
            if (ns != g_wScrollTop) {
                g_wScrollTop = ns;
                g_wHover = 0;
                widget_tip_hide();
                if (g_set.showWidget) widget_paint_layer();
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (g_wPassThrough) return 0;
        g_pressedCheckId = 0;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000) {
            widget_start_mouse_poll();
            widget_poll_mouse();
            return 0;
        }
        float s = g_widgetDpi / 96.f, mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
        long long hitId = 0;
        for (const auto& r : g_wrows) if (rf_has(r.check, mx, my)) { hitId = r.id; break; }
        if (hitId) { g_pressedCheckId = hitId; return 0; } // 在 UP 里配对处理，避免拖动/穿透切换误触
        if (g_set.widgetLocked) return 0; // 位置锁定后仍可勾选、Ctrl 穿透、双击和右键
        widget_tip_hide();
        widget_stop_mouse_poll();
        // 置顶与贴桌面两种层级都允许按住卡片空白处拖动
        g_dragging = true; g_dragMoved = false;
        GetCursorPos(&g_dragStartCursor);
        g_dragStartX = g_set.widgetX; g_dragStartY = g_set.widgetY;
        SetCapture(h);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_wPassThrough) { g_pressedCheckId = 0; return 0; }
        long long pressed = g_pressedCheckId;
        g_pressedCheckId = 0;
        if (g_dragging) {
            g_dragging = false;
            ReleaseCapture();
            if (g_dragMoved) save_setting(L"widget_x", tw(g_set.widgetX));
            if (g_dragMoved) save_setting(L"widget_y", tw(g_set.widgetY));
            g_dragMoved = false;
            return 0;
        }
        if (!pressed) return 0; // 只有按下和松开都落在同一个圆圈上才触发
        float s = g_widgetDpi / 96.f, mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
        long long hitId = 0; bool hitCheck = false;
        for (const auto& r : g_wrows) {
            if (rf_has(r.check, mx, my)) { hitId = r.id; hitCheck = true; break; }
        }
        if (hitCheck && hitId && hitId == pressed) {
            // 停留期内再次点击同一圆圈 → 撤销完成
            if (hitId == g_wPendingId || hitId == g_wFlashId) {
                widget_undo_completed(hitId);
                return 0;
            }
            Todo* t = find_todo(hitId);
            if (!t || t->done) return 0;
            // 记录当前在未完成列表中的序号（与 widget_draw 使用同一个排序规则）
            vector<const Todo*> open;
            for (const auto& o : g_todos) if (!o.done && o.due <= g_today) open.push_back(&o);
            std::sort(open.begin(), open.end(), todo_less);
            int idx = 0;
            for (int i = 0; i < (int)open.size(); i++) if (open[i]->id == hitId) { idx = i; break; }
            widget_complete_todo(h, hitId, idx);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (g_wPassThrough) return 0;
        g_pressedCheckId = 0;
        // 快速连点圆圈（系统判定为双击）时，若仍在停留期则按「再次点击撤销」处理；圆圈上的双击不打开主界面
        float s = g_widgetDpi / 96.f, mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
        for (const auto& r : g_wrows) {
            if (!rf_has(r.check, mx, my)) continue;
            if (r.id == g_wPendingId || r.id == g_wFlashId) widget_undo_completed(r.id);
            return 0;
        }
        // 两种层级都支持双击空白处打开主界面（贴桌面模式不再穿透给桌面图标）
        widget_tip_hide();
        PostMessageW(g_main, WM_RIJI_SHOW, 0, 0);
        return 0;
    }
    case WM_RBUTTONUP:
        if (g_wPassThrough) return 0;
        g_pressedCheckId = 0;
        if (g_dragging) { g_dragging = false; ReleaseCapture(); g_dragMoved = false; }
        widget_tip_hide();
        widget_menu();
        return 0;
    case WM_TIMER:
        switch (wp) {
        case TIMER_WIDGET_PENDING:
            KillTimer(h, TIMER_WIDGET_PENDING);
            if (g_wPendingId) {
                g_wFlashId = g_wPendingId;
                g_wPendingId = 0;
                SetTimer(h, TIMER_WIDGET_FLASH, 1200, nullptr);
            }
            if (g_set.showWidget && !g_wLockHidden) widget_paint_layer();
            break;
        case TIMER_WIDGET_FLASH: {
            KillTimer(h, TIMER_WIDGET_FLASH);
            long long id = g_wFlashId;
            g_wFlashId = 0;
            if (id) on_data_changed(); // 完成保留在库里，挂件列表淡出移除，主界面同步
            else if (g_set.showWidget) widget_paint_layer();
            break;
        }
        case TIMER_WIDGET_MOUSE:
            widget_poll_mouse();
            break;
        case TIMER_WIDGET_TIP:
            KillTimer(h, TIMER_WIDGET_TIP);
            if (g_wTipRowId && !g_wTipText.empty()) widget_tip_show();
            break;
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (g_dragging) { g_dragging = false; g_dragMoved = false; }
        return 0;
    case WM_DPICHANGED: {
        g_widgetDpi = HIWORD(wp);
        widget_tip_hide();
        RECT* pr = (RECT*)lp;
        if (!g_childAttached) {
            SetWindowPos(h, nullptr, pr->left, pr->top, pr->right - pr->left, pr->bottom - pr->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (g_set.showWidget) widget_paint_layer();
        return 0;
    }
    case WM_DESTROY:
        if (g_widget == h) {
            if (g_wTip && IsWindow(g_wTip) && g_wTipShown) ShowWindow(g_wTip, SW_HIDE);
            g_wTipShown = false;
            g_wMousePolling = false;
            g_wPassThrough = false;
            g_widget = nullptr;
            g_childAttached = false;
        }
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* 长文本气泡窗口过程：只负责承载 UpdateLayeredWindow 的内容，不参与输入 */
LRESULT CALLBACK WidgetTipProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ======================= 创建 ======================= */
void widget_create() {
    if (widget_alive()) return;
    g_widget = nullptr;
    g_childAttached = false;
    g_wPassThrough = false;
    g_wMousePolling = false;
    g_widgetDpi = g_mainDpi ? g_mainDpi : GetDpiForSystem();
    DWORD ex = (DWORD)widget_base_exstyle(true);
    g_widget = CreateWindowExW(ex, L"RijiWidgetClass", L"日迹挂件", WS_POPUP | WS_CLIPSIBLINGS, 0, 0, 10, 10, nullptr, nullptr, g_inst, nullptr);
    if (!g_widget) return;
    if (g_set.showWidget) widget_set_visible(true);
}



