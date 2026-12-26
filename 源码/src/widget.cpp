// 日迹 · 桌面挂件（分层窗口：始终置顶 / 贴到桌面）
#include "app.h"

using namespace Gdiplus;

static wstring tw(long long v) { return std::to_wstring(v); }
static HWND g_widgetWrap = nullptr;
static bool g_childAttached = false;
static int g_widgetDpi = 96;
static int g_widgetW = 0, g_widgetH = 0;       // 当前物理像素尺寸
static const float WDP = 304.f, PADX = 18.f;   // 逻辑宽、左右内边距
static long long g_wHover = 0;
static bool g_dragging = false, g_dragMoved = false;
static POINT g_dragStartCursor = { 0, 0 };
static int g_dragStartX = 0, g_dragStartY = 0;

// 勾选后的短暂停留：pending(0.8s 绿勾划线) → flash(1.2s 更淡) → 移出挂件列表（真正完成，写库保留）
static long long g_wPendingId = 0;
static int g_wPendingLeft = 0, g_wPendingIndex = 0;
static long long g_wFlashId = 0;
static int g_wFlashLeft = 0;

struct WRow { long long id; bool doneStyle; int late; wstring text; RF check; RF row; };
static vector<WRow> g_wrows;
static float g_wRowsTop = 46.f, g_wRowsBottom = 46.f;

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

/* ======================= WorkerW 查找 ======================= */
static HWND widget_find_workerw() {
    HWND prog = FindWindowW(L"Progman", nullptr);
    if (!prog) return nullptr;
    HWND w = FindWindowExW(prog, nullptr, L"WorkerW", nullptr);
    if (w) return w;
    struct Ctx { HWND prog; HWND result; } ctx = { prog, nullptr };
    EnumWindows([](HWND top, LPARAM lp) -> BOOL {
        Ctx* c = (Ctx*)lp;
        if (top != c->prog) {
            HWND def = FindWindowExW(top, nullptr, L"SHELLDLL_DefView", nullptr);
            if (def) {
                HWND wk = FindWindowExW(nullptr, top, L"WorkerW", nullptr);
                if (wk) { c->result = wk; return FALSE; }
            }
        }
        return TRUE;
    }, (LPARAM)&ctx);
    return ctx.result;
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

// 绘制到 32bpp 预乘 DIB（指针由调用方提供），返回逻辑总高度
static float widget_draw(void* bits, int pxW, int pxH) {
    float s = g_widgetDpi / 96.f;
    const Palette& p = g_pal;
    vector<const Todo*> open;
    for (const auto& t : g_todos) if (!t.done && t.due <= g_today) open.push_back(&t);
    std::sort(open.begin(), open.end(), [](const Todo* a, const Todo* b) {
        if (a->due != b->due) return a->due < b->due;
        if (a->created != b->created) return a->created < b->created;
        return a->id < b->id;
    });
    open.erase(std::remove_if(open.begin(), open.end(), [](const Todo* t) {
        return t->id == g_wPendingId || t->id == g_wFlashId;
    }), open.end());
    // 插入正在停留的已完成项（若有）
    const Todo* pendingTodo = nullptr; const Todo* flashTodo = nullptr;
    if (g_wPendingId) { const Todo* t = find_todo(g_wPendingId); if (t && t->done) pendingTodo = t; }
    if (g_wFlashId) { const Todo* t = find_todo(g_wFlashId); if (t && t->done) flashTodo = t; }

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

    g_wrows.clear();
    float y = 46.f;
    for (size_t i = 0; i < items.size(); i++) {
        const Todo* t = items[i].t;
        bool doneStyle = items[i].doneStyle;
        int late = today_days() - days_of_date(t->due);
        bool overdue = (!doneStyle && t->due < g_today);
        float rowH = 40.f;
        WRow r;
        r.id = t->id; r.doneStyle = doneStyle; r.late = late; r.text = t->text;
        r.row = { PADX - 6, y, WDP - PADX + 6, y + rowH };
        r.check = { PADX - 4, y + 2, PADX + 32, y + rowH - 2 };
        g_wrows.push_back(r);
        y += rowH;
    }
    g_wRowsTop = 46.f;
    g_wRowsBottom = y;
    bool empty = items.empty();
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
        // 卡片底
        fill_round(g, 1.5f, 1.5f, WDP - 3, H - 3, 16, p.card, 255);
        stroke_round(g, 1.5f, 1.5f, WDP - 3, H - 3, 16, p.border, 255, 1.2f);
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
            const WRow& r = g_wrows[i];
            const Todo* t = find_todo(r.id);
            if (!t) continue;
            bool hov = (g_wHover == r.id);
            if (hov) {
                fill_round(g, r.row.l, r.row.t + 2, r.row.r - r.row.l, (r.row.b - r.row.t) - 4, 10, p.bg, 235);
            }
            float cy = (r.row.t + r.row.b) / 2;
            if (r.doneStyle) {
                // 停留项：勾选变浅 + 划线；进入 flash 阶段后更淡（颜色向卡片底色混合，不动背景透明度）
                bool isFlash = (g_wFlashId != 0 && r.id == g_wFlashId) || (g_wPendingId != 0 && g_wPendingLeft <= 0 && r.id == g_wPendingId);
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
                bool chov = hov;
                draw_circle_check(g, PADX + 10, cy, 9.5f, false, chov ? p.green : mixc(p.faint, p.muted, 0.35f), p.green, 0xFFFFFF, 1.7f);
                float tx = PADX + 32, textW = innerW - 32;
                wstring pillTxt;
                float pw = 0;
                if (overdue) {
                    pillTxt = L"已过期 " + tw(r.late) + L" 天";
                    pw = pill_w(g, pillTxt, g_fonts.tiny, 7);
                    textW -= pw + 8;
                }
                txt(g, r.text, g_fonts.bodyS, p.text, tx, r.row.t, textW, r.row.b - r.row.t, HA_LEFT, VA_MID);
                if (overdue) {
                    float realW = text_w(g, r.text, g_fonts.bodyS) - 4.f;
                    float px = tx + std::min(realW, textW) + 8;
                    fill_round(g, px, cy - 9.5f, pw, 19, 9.5f, p.dangerSoft);
                    txt(g, pillTxt, g_fonts.tiny, p.danger, px, cy - 9.5f, pw, 19, HA_CENTER, VA_MID);
                }
            }
        }
        // 底部提示
        float fy = empty ? 46.f + 52.f : y + 3;
        txt(g, L"双击打开主界面 · 右键切换层级", g_fonts.tiny, mixc(p.muted, p.faint, 0.25f), PADX, fy, innerW, 22, HA_CENTER, VA_MID);
    }
    return H;
}

/* ======================= 分层窗口更新 ======================= */
static void widget_resize_window(int x, int y, int w, int h) {
    if (!g_widget) return;
    if (g_childAttached && g_widgetWrap) {
        g_set.widgetX = x; g_set.widgetY = y;
        SetWindowPos(g_widgetWrap, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        SetWindowPos(g_widget, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    } else {
        SetWindowPos(g_widget, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

static void widget_paint_layer() {
    if (!g_widget) return;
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

/* ======================= 层级切换 ======================= */
static bool widget_want_desktop() {
    return g_set.widgetLevel == 1 && g_set.wpCoexist;
}

static bool attach_desktop() {
    HWND ww = widget_find_workerw();
    if (!ww) return false;
    if (!g_widgetWrap) {
        g_widgetWrap = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 10, 10, ww, nullptr, g_inst, nullptr);
        if (!g_widgetWrap) return false;
    } else {
        SetParent(g_widgetWrap, ww);
    }
    SetWindowLongPtrW(g_widget, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS);
    SetWindowLongPtrW(g_widget, GWL_EXSTYLE, WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE);
    SetParent(g_widget, g_widgetWrap);
    g_childAttached = true;
    ShowWindow(g_widgetWrap, SW_SHOWNA);
    return true;
}

static void attach_topmost() {
    if (g_childAttached) {
        SetParent(g_widget, nullptr);
        g_childAttached = false;
        if (g_widgetWrap) ShowWindow(g_widgetWrap, SW_HIDE);
    }
    LONG_PTR style = GetWindowLongPtrW(g_widget, GWL_STYLE);
    style &= ~WS_CHILD;
    SetWindowLongPtrW(g_widget, GWL_STYLE, style);
    SetWindowLongPtrW(g_widget, GWL_EXSTYLE, WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
}

static void widget_attach_and_paint(bool desktop, int wPx, int hPx) {
    if (desktop) {
        if (!g_childAttached) attach_desktop();
        if (g_widgetWrap) ShowWindow(g_widgetWrap, SW_SHOWNA);
        widget_resize_window(g_set.widgetX, g_set.widgetY, wPx, hPx);
    } else {
        attach_topmost();
        widget_resize_window(g_set.widgetX, g_set.widgetY, wPx, hPx);
        SetWindowPos(g_widget, HWND_TOPMOST, g_set.widgetX, g_set.widgetY, wPx, hPx, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    widget_paint_layer();
}

static void widget_select_level() {
    if (!g_widget) return;
    bool wantDesk = widget_want_desktop() && g_set.showWidget;
    HWND targetW = wantDesk ? widget_find_workerw() : nullptr;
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
        widget_attach_and_paint(true, pxW, pxH);
    } else {
        widget_clamp_pos(pxW, pxH);
        widget_attach_and_paint(false, pxW, pxH);
    }
    // 贴桌面时隐藏图标之后确保挂件可见
    if (g_set.showWidget && g_widget) ShowWindow(g_widget, SW_SHOWNA);
}

/* ======================= 对外接口 ======================= */
void widget_refresh() {
    if (!g_widget || !g_set.showWidget) return;
    widget_paint_layer();
}
void widget_opacity_changed() {
    if (!g_widget || !g_set.showWidget) return;
    widget_paint_layer();
}
void widget_apply_level() {
    if (!g_widget) return;
    if (!g_set.showWidget) return;
    widget_select_level();
    if (g_main && g_set.widgetLevel == 1 && g_set.wpCoexist) {
        SetTimer(g_main, TIMER_LAYER, 1200, nullptr);
    } else if (g_main) {
        KillTimer(g_main, TIMER_LAYER);
    }
}
void widget_relayer_tick() {
    if (!g_widget || !g_set.showWidget) return;
    bool wantDesk = widget_want_desktop();
    if (wantDesk) {
        HWND ww = widget_find_workerw();
        if (!ww) {
            // 桌面层暂时不存在（如壁纸引擎正在切换），退回置顶层，稍后再试
            if (!g_childAttached) return;
            widget_select_level();
            return;
        }
        HWND curWrapParent = g_widgetWrap ? GetParent(g_widgetWrap) : nullptr;
        bool need = !g_childAttached || GetParent(g_widget) != g_widgetWrap || curWrapParent != ww;
        if (need) widget_select_level(); // 壁纸引擎重建了桌面层：重新贴合
    } else if (g_childAttached) {
        widget_select_level();
    }
}
void widget_set_visible(bool show) {
    if (!g_widget) return;
    if (show) {
        ShowWindow(g_widget, SW_SHOWNA);
        widget_apply_level();
        if (g_main && g_set.widgetLevel == 1) SetTimer(g_main, TIMER_LAYER, 1200, nullptr);
    } else {
        ShowWindow(g_widget, SW_HIDE);
        if (g_widgetWrap) ShowWindow(g_widgetWrap, SW_HIDE);
        if (g_main) KillTimer(g_main, TIMER_LAYER);
        g_wHover = 0;
    }
}
void widget_destroy() {
    if (g_main) KillTimer(g_main, TIMER_LAYER);
    if (g_widget) { DestroyWindow(g_widget); g_widget = nullptr; }
    if (g_widgetWrap) { DestroyWindow(g_widgetWrap); g_widgetWrap = nullptr; }
}

// 主窗口切到「壁纸取色」时：临时隐藏主窗与挂件，取色后恢复
void widget_hide_for_pick() {
    if (!g_main) return;
    if (g_set.showWidget && g_widget) {
        ShowWindow(g_widget, SW_HIDE);
        if (g_widgetWrap) ShowWindow(g_widgetWrap, SW_HIDE);
    }
    ShowWindow(g_main, SW_HIDE);
}
void widget_restore_after_pick() {
    if (!g_main) return;
    ShowWindow(g_main, SW_SHOW);
    SetForegroundWindow(g_main);
    if (g_set.showWidget && g_widget) widget_set_visible(true);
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
    }
}

/* ======================= 挂件窗口过程 ======================= */
LRESULT CALLBACK WidgetWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_NCHITTEST: return HTCLIENT;
    case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr, IDC_ARROW)); return TRUE;
    case WM_MOUSEMOVE: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        float s = g_widgetDpi / 96.f, mx = pt.x / s, my = pt.y / s;
        if (g_dragging && g_set.widgetLevel == 0) {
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
                g_set.widgetX = nx; g_set.widgetY = ny;
                SetWindowPos(h, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
            }
            return 0;
        }
        long long newHover = 0;
        for (const auto& r : g_wrows) if (rf_has(r.row, mx, my)) { newHover = r.id; break; }
        if (newHover != g_wHover) {
            g_wHover = newHover;
            if (g_set.showWidget) widget_paint_layer();
        }
        TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (!g_dragging && g_wHover != 0) { g_wHover = 0; if (g_set.showWidget) widget_paint_layer(); }
        return 0;
    case WM_LBUTTONDOWN: {
        float s = g_widgetDpi / 96.f, mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
        bool hitCheck = false;
        for (const auto& r : g_wrows) if (rf_has(r.check, mx, my)) { hitCheck = true; break; }
        if (hitCheck) return 0; // 在 UP 里处理，避免拖动误触
        if (g_set.widgetLevel == 0) {
            g_dragging = true; g_dragMoved = false;
            GetCursorPos(&g_dragStartCursor);
            g_dragStartX = g_set.widgetX; g_dragStartY = g_set.widgetY;
            SetCapture(h);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_dragging) {
            g_dragging = false;
            ReleaseCapture();
            if (g_dragMoved) save_setting(L"widget_x", tw(g_set.widgetX));
            if (g_dragMoved) save_setting(L"widget_y", tw(g_set.widgetY));
            g_dragMoved = false;
            return 0;
        }
        float s = g_widgetDpi / 96.f, mx = GET_X_LPARAM(lp) / s, my = GET_Y_LPARAM(lp) / s;
        long long hitId = 0; bool hitCheck = false;
        for (const auto& r : g_wrows) {
            if (rf_has(r.check, mx, my)) { hitId = r.id; hitCheck = true; break; }
        }
        if (hitCheck && hitId) {
            if (hitId == g_wPendingId || hitId == g_wFlashId) return 0;
            Todo* t = find_todo(hitId);
            if (!t || t->done) return 0;
            // 记录当前在未完成列表中的序号
            int idx = 0, cnt = 0;
            for (const auto& o : g_todos) if (!o.done && o.due <= g_today) cnt++;
            vector<const Todo*> open;
            for (const auto& o : g_todos) if (!o.done && o.due <= g_today) open.push_back(&o);
            std::sort(open.begin(), open.end(), [](const Todo* a, const Todo* b) {
                if (a->due != b->due) return a->due < b->due;
                if (a->created != b->created) return a->created < b->created;
                return a->id < b->id;
            });
            for (int i = 0; i < (int)open.size(); i++) if (open[i]->id == hitId) { idx = i; break; }
            // 清掉上一个尚未结束的停留
            if (g_wPendingId || g_wFlashId) {
                KillTimer(h, 2); KillTimer(h, 1);
                g_wPendingId = 0; g_wFlashId = 0; g_wPendingLeft = 0; g_wFlashLeft = 0;
            }
            db_set_todo_done(hitId, true);
            g_wPendingId = hitId; g_wPendingLeft = 1; g_wPendingIndex = idx;
            g_wHover = 0;
            SetTimer(h, 2, 800, nullptr);
            widget_paint_layer();
            if (g_main) InvalidateRect(g_main, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK:
        if (g_set.widgetLevel == 0) PostMessageW(g_main, WM_RIJI_SHOW, 0, 0);
        return 0;
    case WM_RBUTTONUP:
        if (g_dragging) { g_dragging = false; ReleaseCapture(); g_dragMoved = false; }
        widget_menu();
        return 0;
    case WM_TIMER:
        if (wp == 2) {
            KillTimer(h, 2);
            if (g_wPendingId) { g_wFlashId = g_wPendingId; g_wFlashLeft = 1; g_wPendingId = 0; g_wPendingLeft = 0; }
            SetTimer(h, 1, 1200, nullptr);
            if (g_set.showWidget) widget_paint_layer();
        } else if (wp == 1) {
            KillTimer(h, 1);
            long long id = g_wFlashId;
            g_wFlashId = 0; g_wFlashLeft = 0;
            if (id) { on_data_changed(); } // 完成保留在库里，挂件列表里淡出移除，主界面同步
            else if (g_set.showWidget) widget_paint_layer();
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (g_dragging) { g_dragging = false; g_dragMoved = false; }
        return 0;
    case WM_DPICHANGED: {
        g_widgetDpi = HIWORD(wp);
        RECT* pr = (RECT*)lp;
        if (g_set.widgetLevel == 0) {
            SetWindowPos(h, nullptr, pr->left, pr->top, pr->right - pr->left, pr->bottom - pr->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (g_set.showWidget) widget_paint_layer();
        return 0;
    }
    case WM_DESTROY:
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ======================= 创建 ======================= */
void widget_create() {
    g_widgetDpi = g_mainDpi ? g_mainDpi : GetDpiForSystem();
    DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    g_widget = CreateWindowExW(ex, L"RijiWidgetClass", L"日迹挂件", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, g_inst, nullptr);
    if (!g_widget) return;
    if (g_set.showWidget) widget_set_visible(true);
}



