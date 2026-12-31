// 日迹 · 主窗口：四个页面 + 交互 + 输入对话框 + 日期选择弹层
#include "app.h"

using namespace Gdiplus;

/* ======================= 内部状态 ======================= */
static HWND g_editAdd = nullptr, g_editMemo = nullptr;
static WNDPROC g_editAddOld = nullptr, g_editMemoOld = nullptr;
static HFONT g_editUiFont = nullptr;

static HDC g_canvasDc = nullptr;
static HBITMAP g_canvasBmp = nullptr;
static void* g_canvasBits = nullptr;
static int g_canvasW = 0, g_canvasH = 0;
static bool g_fontsReady = false;

// g_today / g_addDate / g_selDate / g_page 定义在 app.h（与挂件共享）
static int g_calY = 2026, g_calM = 1;
static float g_scroll[4] = { 0, 0, 0, 0 };
static float g_scrollMax[4] = { 0, 0, 0, 0 };
static bool g_memoComposerOpen = false;
static wstring g_toast;
static RF g_opacityTrack = { 0, 0, 0, 0 };
static bool g_sliderDragging = false;
static wstring g_autoInkPrevMode; // 选「夜墨」前的明暗模式，切回浅色预设时恢复
static int g_hkMod = 3, g_hkVk = VK_SPACE;   // 全局快捷录入：1 Alt / 2 Ctrl / 4 Shift / 8 Win
static bool g_hkRegistered = false;

static wstring tw(long long v) { return std::to_wstring(v); }
static wstring short_text(const wstring& s, size_t n) {
    if (s.size() <= n) return s;
    return s.substr(0, n) + L"…";
}
static bool confirm_box(const wchar_t* text) {
    return MessageBoxW(g_main, text, L"日迹", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) == IDOK;
}

/* ======================= 热区 / 悬停 ======================= */
static void add_hot(float x, float y, float w, float h, int kind, long long id = 0, int aux = 0) {
    Hot t; t.rc = rf_make(x, y, w, h); t.kind = kind; t.id = id; t.aux = aux;
    g_hots.push_back(t);
}
wstring hot_key(int kind, long long id, int aux) {
    wchar_t b[64]; swprintf(b, 64, L"%d:%lld:%d", kind, id, aux);
    return b;
}
bool is_hover(int kind, long long id, int aux) {
    return !g_hoverKey.empty() && g_hoverKey == hot_key(kind, id, aux);
}
static Hot* hot_at(float x, float y) {
    for (int i = (int)g_hots.size() - 1; i >= 0; --i) if (rf_has(g_hots[i].rc, x, y)) return &g_hots[i];
    return nullptr;
}
static bool is_clickable(int kind) {
    return kind != HK_NONE && kind != HK_ROW_HOVER;
}

/* ======================= 字体 / 画布 ======================= */
void fonts_ensure() {
    if (!g_fontsReady) { fonts_init(1.f); g_fontsReady = true; }
}
void release_canvas() {
    if (g_canvasDc) { DeleteDC(g_canvasDc); g_canvasDc = nullptr; }
    if (g_canvasBmp) { DeleteObject(g_canvasBmp); g_canvasBmp = nullptr; g_canvasBits = nullptr; }
    g_canvasW = g_canvasH = 0;
}
static void ensure_canvas(int w, int h) {
    if (g_canvasDc && g_canvasBmp && g_canvasW == w && g_canvasH == h) return;
    release_canvas();
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    g_canvasBmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &g_canvasBits, nullptr, 0);
    g_canvasDc = CreateCompatibleDC(screen);
    if (g_canvasBmp && g_canvasDc) SelectObject(g_canvasDc, g_canvasBmp);
    ReleaseDC(nullptr, screen);
    g_canvasW = w; g_canvasH = h;
}

void apply_dwm_theme(HWND h) {
    if (!h) return;
    BOOL d = g_effectiveDark ? TRUE : FALSE;
    DwmSetWindowAttribute(h, 20, &d, sizeof(d));
    COLORREF cap = RGB((g_pal.side >> 16) & 255, (g_pal.side >> 8) & 255, g_pal.side & 255);
    DwmSetWindowAttribute(h, 35, &cap, sizeof(cap));
    COLORREF tc = RGB((g_pal.text >> 16) & 255, (g_pal.text >> 8) & 255, g_pal.text & 255);
    DwmSetWindowAttribute(h, 36, &tc, sizeof(tc));
}

void show_toast(const wstring& msg, UINT ms) {
    g_toast = msg;
    if (g_main) {
        KillTimer(g_main, TIMER_TOAST);
        SetTimer(g_main, TIMER_TOAST, ms, nullptr);
        InvalidateRect(g_main, nullptr, FALSE);
    }
}

/* ======================= EDIT 控件 ======================= */
static LRESULT CALLBACK EditSubProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    bool isAdd = (h == g_editAdd);
    WNDPROC oldp = isAdd ? g_editAddOld : g_editMemoOld;
    if (m == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            if (isAdd) { PostMessageW(GetParent(h), WM_RIJI_EDIT_DONE, ROLE_ADD, 0); return 0; }
            if (GetKeyState(VK_CONTROL) & 0x8000) { PostMessageW(GetParent(h), WM_RIJI_EDIT_DONE, ROLE_MEMO, 0); return 0; }
        } else if (wp == VK_ESCAPE) {
            PostMessageW(GetParent(h), WM_RIJI_EDIT_CANCEL, isAdd ? ROLE_ADD : ROLE_MEMO, 0);
            return 0;
        }
    }
    if (m == WM_CHAR) {
        if (isAdd && (wp == L'\r' || wp == L'\n' || wp == 27)) return 0;
        if (!isAdd && wp == L'\r' && (GetKeyState(VK_CONTROL) & 0x8000)) return 0;
    }
    return CallWindowProcW(oldp, h, m, wp, lp);
}

static void create_edit_controls(HWND parent) {
    g_editAdd = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)IDC_ADDEDIT, g_inst, nullptr);
    g_editAddOld = (WNDPROC)SetWindowLongPtrW(g_editAdd, GWLP_WNDPROC, (LONG_PTR)EditSubProc);
    SendMessageW(g_editAdd, EM_SETCUEBANNER, TRUE, (LPARAM)L"今天要做什么？写完按回车添加");
    SendMessageW(g_editAdd, EM_SETLIMITTEXT, 300, 0);

    g_editMemo = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN, 0, 0, 10, 10, parent, (HMENU)(INT_PTR)IDC_MEMOEDIT, g_inst, nullptr);
    g_editMemoOld = (WNDPROC)SetWindowLongPtrW(g_editMemo, GWLP_WNDPROC, (LONG_PTR)EditSubProc);
    SendMessageW(g_editMemo, EM_SETLIMITTEXT, 2000, 0);
}

static void recreate_edit_font() {
    if (g_editUiFont) { DeleteObject(g_editUiFont); g_editUiFont = nullptr; }
    g_editUiFont = CreateFontW(-(LONG)lround(15.2f * S()), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Microsoft YaHei UI");
    if (g_editAdd) SendMessageW(g_editAdd, WM_SETFONT, (WPARAM)g_editUiFont, TRUE);
    if (g_editMemo) SendMessageW(g_editMemo, WM_SETFONT, (WPARAM)g_editUiFont, TRUE);
}

// 把 DIP 矩形换算成物理像素并摆放 EDIT
static void place_edit(HWND e, RF r, bool show) {
    if (!e) return;
    if (!show) { ShowWindow(e, SW_HIDE); return; }
    MoveWindow(e, (int)lround(r.l * S()), (int)lround(r.t * S()), (int)lround((r.r - r.l) * S()), (int)lround((r.b - r.t) * S()), TRUE);
    if (!IsWindowVisible(e)) ShowWindow(e, SW_SHOWNA);
}
static float client_w_dip() { RECT rc; GetClientRect(g_main, &rc); return rc.right / S(); }
static float client_h_dip() { RECT rc; GetClientRect(g_main, &rc); return rc.bottom / S(); }

static void layout_edits() {
    if (!g_editAdd) return;
    RECT rc; GetClientRect(g_main, &rc);
    float W = rc.right / S();
    float cw = W - 228 - 34;
    bool addShow = (g_page == PAGE_TODAY);
    RF addR = { 228 + 46, 116, 228 + 46 + (cw - 298), 146 };
    place_edit(g_editAdd, addR, addShow);
    bool memoShow = (g_page == PAGE_MEMOS && g_memoComposerOpen);
    float yc = 112 - g_scroll[PAGE_MEMOS]; // 104 + 8
    RF memoR = { 228 + 14, yc + 32, 228 + cw - 14, yc + 32 + 70 };
    place_edit(g_editMemo, memoR, memoShow);
}

/* ======================= 侧边栏 ======================= */
static void paint_sidebar(Graphics& g, float W, float H) {
    const Palette& p = g_pal;
    fill_rect(g, 0, 0, 192, H, p.side);
    fill_rect(g, 191, 0, 1.2f, H, p.border, 190);
    // 品牌
    fill_round(g, 22, 24, 38, 38, 12, p.accent);
    txt(g, L"迹", g_fonts.card, p.onAccent, 22, 24, 38, 38, HA_CENTER, VA_MID);
    txt(g, L"日迹", g_fonts.brand, p.text, 70, 20, 112, 32);
    txt(g, L"桌面待办 · 备忘录", g_fonts.tiny, p.muted, 70, 52, 120, 16);
    // 导航
    struct Nav { const wchar_t* label; int page; };
    const Nav navs[3] = { { L"今天", PAGE_TODAY }, { L"月历", PAGE_CALENDAR }, { L"备忘录", PAGE_MEMOS } };
    float y = 102;
    for (int i = 0; i < 3; i++) {
        bool active = (g_page == navs[i].page);
        bool hov = is_hover(HK_NAV, navs[i].page);
        if (active) {
            fill_round(g, 12, y, 168, 40, 10, p.sideActive);
            stroke_round(g, 12, y, 168, 40, 10, p.border, 120, 1.f);
        } else if (hov) {
            fill_round(g, 12, y, 168, 40, 10, p.card, 150);
        }
        unsigned ic = active ? p.accentDeep : (hov ? p.text : p.textSoft);
        if (i == 0) draw_icon_today(g, 31, y + 20, 18, ic);
        else if (i == 1) draw_icon_cal(g, 31, y + 20, 18, ic);
        else draw_icon_memo(g, 31, y + 20, 18, ic);
        txt(g, navs[i].label, active ? g_fonts.bodyB : g_fonts.body, active ? p.accentDeep : (hov ? p.text : p.textSoft), 50, y, 112, 40, HA_LEFT, VA_MID);
        add_hot(12, y, 168, 40, HK_NAV, 0, navs[i].page);
        y += 44;
    }
    // 底部：固定到桌面
    float by = H - 128;
    bool on = g_set.showWidget;
    bool fh = is_hover(HK_FIX_WIDGET);
    fill_round(g, 14, by, 164, 40, 11, fh ? p.accentDeep : p.accent);
    draw_icon_pin(g, 38, by + 19, 16, p.onAccent, 235);
    txt(g, on ? L"挂件已固定" : L"固定到桌面", g_fonts.btn, p.onAccent, 52, by, 120, 40, HA_LEFT, VA_MID);
    add_hot(14, by, 164, 40, HK_FIX_WIDGET);
    txt(g, L"挂件只显示没做完的待办", g_fonts.tiny, p.muted, 14, by + 46, 164, 16, HA_CENTER, VA_MID);
    // 设置
    float sy = H - 56;
    bool sactive = (g_page == PAGE_SETTINGS), shov = is_hover(HK_NAV, 0, PAGE_SETTINGS);
    if (sactive) {
        fill_round(g, 12, sy, 168, 40, 10, p.sideActive);
        stroke_round(g, 12, sy, 168, 40, 10, p.border, 120, 1.f);
    } else if (shov) fill_round(g, 12, sy, 168, 40, 10, p.card, 150);
    unsigned sc = sactive ? p.accentDeep : (shov ? p.text : p.textSoft);
    draw_icon_settings(g, 31, sy + 20, 18, sc);
    txt(g, L"设置", sactive ? g_fonts.bodyB : g_fonts.body, sc, 50, sy, 112, 40, HA_LEFT, VA_MID);
    add_hot(12, sy, 168, 40, HK_NAV, 0, PAGE_SETTINGS);
}

/* ======================= 今天页 ======================= */
static void sec_head(Graphics& g, const wstring& title, int count, float x, float y) {
    const Palette& p = g_pal;
    txt(g, title, g_fonts.smallB, p.muted, x + 2, y, 260, 20, HA_LEFT, VA_MID);
    float twd = text_w(g, title, g_fonts.smallB) - 3.f;
    wstring cs = tw(count);
    float pw = pill_w(g, cs, g_fonts.tiny, 7);
    fill_round(g, x + 2 + twd + 7, y + 2, pw, 17, 8.5f, mixc(p.side, p.border, 0.5f));
    txt(g, cs, g_fonts.tiny, p.muted, x + 2 + twd + 7, y + 2, pw, 17, HA_CENTER, VA_MID);
}

static wstring chip_label(const wstring& ds) {
    wstring rel = rel_day(ds);
    if (rel == L"今天") return L"今天 · " + md_text(ds);
    if (rel == L"明天") return L"明天 · " + md_text(ds);
    if (rel == L"昨天") return L"昨天 · " + md_text(ds);
    return md_text(ds) + L" · " + weekday_short(ds);
}

static void paint_today(Graphics& g, float W, float H) {
    const Palette& p = g_pal;
    float cx = 228, cw = W - 228 - 34;
    int openCount = 0, doneCount = 0;
    vector<const Todo*> open, done;
    for (const auto& t : g_todos) {
        if (!t.done && t.due <= g_today) open.push_back(&t);
        if (t.done && t.completedDate == g_today) done.push_back(&t);
    }
    std::sort(open.begin(), open.end(), [](const Todo* a, const Todo* b) {
        if (a->due != b->due) return a->due < b->due;
        if (a->created != b->created) return a->created < b->created;
        return a->id < b->id;
    });
    std::sort(done.begin(), done.end(), [](const Todo* a, const Todo* b) {
        if (a->completedTs != b->completedTs) return a->completedTs < b->completedTs;
        return a->id < b->id;
    });
    openCount = (int)open.size(); doneCount = (int)done.size();

    // 头部
    txt(g, L"今天", g_fonts.h1, p.text, cx, 22, 300, 40);
    int ty, tm, td; civil_from_days(today_days(), ty, tm, td);
    wstring sub = tw(ty) + L"年" + tw(tm) + L"月" + tw(td) + L"日 " + weekday_full(g_today) + L" · " + tw(openCount) + L" 项待完成 · 今日已完成 " + tw(doneCount);
    txt(g, sub, g_fonts.small, p.muted, cx, 63, cw, 20);

    // 添加卡片
    float acY = 100, acH = 58;
    fill_round(g, cx, acY, cw, acH, 14, p.card);
    stroke_round(g, cx, acY, cw, acH, 14, p.border, 255, 1.f);
    draw_plus(g, cx + 25, acY + acH / 2, 13, p.accentDeep, 1.8f);
    // EDIT 覆盖在 (cx+46, acY+14, cw-298, 30)，此处留白由 EDIT 自己显示
    // 日期 chip
    float btnW = 72, btnX = cx + cw - 14 - btnW;
    float chipW = 146, chipX = btnX - 10 - chipW;
    bool chipHov = is_hover(HK_ADD_DATE);
    fill_round(g, chipX, acY + 13, chipW, 32, 10, chipHov ? mixc(p.accentSoft, p.accent, 0.12f) : p.accentSoft);
    draw_icon_cal(g, chipX + 17, acY + 29, 14, p.accentDeep);
    txt(g, chip_label(g_addDate), g_fonts.small, p.accentDeep, chipX + 28, acY + 13, chipW - 34, 32, HA_LEFT, VA_MID);
    add_hot(chipX, acY + 13, chipW, 32, HK_ADD_DATE);
    // 添加按钮
    bool btnHov = is_hover(HK_ADD_BTN);
    fill_round(g, btnX, acY + 13, btnW, 32, 10, btnHov ? p.accentDeep : p.accent);
    txt(g, L"添加", g_fonts.btn, p.onAccent, btnX, acY + 13, btnW, 32, HA_CENTER, VA_MID);
    add_hot(btnX, acY + 13, btnW, 32, HK_ADD_BTN);
    // 当前目标日期提示（非今天时在输入框右侧区域显示由 chip 承担）

    // 列表区域
    float listTop = 180;
    GraphicsState st = g.Save();
    g.SetClip(RectF(cx - 8, listTop - 4, cw + 16, H - listTop - 6));
    float y = listTop + 2 - g_scroll[PAGE_TODAY];
    float rowR = cx + cw;
    auto strike = [&](float x, float yLine, float w) {
        stroke_line(g, x, yLine, x + w, yLine, mixc(p.done, p.bg, 0.22f), 255, 1.4f);
    };

    // —— 待完成 ——
    sec_head(g, L"待完成", openCount, cx, y);
    y += 28;
    if (open.empty()) {
        txt(g, L"今天没有待完成的待办，轻松一下。", g_fonts.small, p.muted, cx + 8, y + 6, cw - 16, 22);
        y += 42;
    }
    for (const Todo* tp : open) {
        const Todo& t = *tp;
        bool overdue = t.due < g_today;
        int lateDays = today_days() - days_of_date(t.due);
        float rowH = overdue ? 60.f : 48.f;
        RF row = { cx - 6, y, rowR + 6, y + rowH };
        bool rh = is_hover(HK_ROW_HOVER, t.id);
        if (rh) {
            fill_round(g, row.l, row.t + 1, row.r - row.l, rowH - 2, 11, p.card);
            stroke_round(g, row.l, row.t + 1, row.r - row.l, rowH - 2, 11, p.border, 140, 1.f);
        }
        add_hot(row.l, row.t, row.r - row.l, rowH, HK_ROW_HOVER, t.id);
        // 勾选圈
        bool chov = is_hover(HK_TODO_CHECK, t.id);
        draw_circle_check(g, cx + 20, y + rowH / 2, 10.f, false, chov ? p.green : mixc(p.faint, p.muted, 0.35f), p.green, 0xFFFFFF, 1.8f);
        add_hot(cx + 4, y + rowH / 2 - 18, 34, 36, HK_TODO_CHECK, t.id);
        // 标题 + 过期胶囊
        float titleX = cx + 42, availW = cw - 42 - 46;
        wstring pillTxt = overdue ? (L"已过期 " + tw(lateDays) + L" 天") : L"";
        float pw = overdue ? pill_w(g, pillTxt, g_fonts.tiny, 8) : 0;
        float titleW = overdue ? availW - pw - 8 : availW;
        if (overdue) {
            txt(g, t.text, g_fonts.body, p.text, titleX, y + 6, titleW, 24, HA_LEFT, VA_MID);
            float realW = text_w(g, t.text, g_fonts.body) - 4.f;
            float px = titleX + std::min(realW, titleW) + 8;
            fill_round(g, px, y + 9, pw, 19, 9.5f, p.dangerSoft);
            txt(g, pillTxt, g_fonts.tiny, p.danger, px, y + 9, pw, 19, HA_CENTER, VA_MID);
            wstring meta = L"原定 " + md_text(t.due) + L"（" + weekday_full(t.due) + L"）";
            txt(g, meta, g_fonts.tiny, p.muted, titleX, y + 32, availW, 18, HA_LEFT, VA_MID);
        } else {
            txt(g, t.text, g_fonts.body, p.text, titleX, y, titleW, rowH, HA_LEFT, VA_MID);
        }
        // ⋯ 菜单
        bool mhov = is_hover(HK_TODO_MENU, t.id);
        if (mhov) fill_round(g, cx + cw - 38, y + rowH / 2 - 15, 30, 30, 8, p.lineSoft);
        SolidBrush dotb(GC(mhov ? p.text : p.muted));
        for (int k = -1; k <= 1; k++) g.FillEllipse(&dotb, cx + cw - 23 - 1.7f, y + rowH / 2 + k * 5.2f - 1.7f, 3.4f, 3.4f);
        add_hot(cx + cw - 42, y + rowH / 2 - 18, 38, 36, HK_TODO_MENU, t.id);
        if (!rh) stroke_line(g, cx + 42, y + rowH, cx + cw - 10, y + rowH, p.lineSoft, 255, 1.f);
        y += rowH;
    }
    y += 12;
    // —— 已完成·今天 ——
    sec_head(g, L"已完成 · 今天", doneCount, cx, y);
    y += 28;
    if (done.empty()) {
        txt(g, L"还没有完成任何待办。", g_fonts.small, p.muted, cx + 8, y + 6, cw - 16, 22);
        y += 38;
    }
    for (const Todo* tp : done) {
        const Todo& t = *tp;
        float rowH = 52.f;
        bool rh = is_hover(HK_ROW_HOVER, t.id);
        if (rh) {
            fill_round(g, cx - 6, y + 1, cw + 12, rowH - 2, 11, p.card);
            stroke_round(g, cx - 6, y + 1, cw + 12, rowH - 2, 11, p.border, 140, 1.f);
        }
        add_hot(cx - 6, y, cw + 12, rowH, HK_ROW_HOVER, t.id);
        bool chov = is_hover(HK_TODO_CHECK, t.id);
        draw_circle_check(g, cx + 20, y + 24, 10.f, true, p.green, chov ? p.accentDeep : p.green, 0xFFFFFF, 2.0f);
        add_hot(cx + 4, y + 6, 34, 36, HK_TODO_CHECK, t.id);
        float titleX = cx + 42, maxW = cw - 42 - 46;
        txt(g, t.text, g_fonts.body, p.done, titleX, y + 7, maxW, 22, HA_LEFT, VA_MID);
        float lineW = std::min(text_w(g, t.text, g_fonts.body) - 4.f, maxW - 4.f);
        if (lineW > 4) strike(titleX + 1, y + 18.5f, lineW);
        wstring meta = hm_from_ts(t.completedTs) + L" 完成";
        if (t.due != g_today) meta += L" · 原定 " + md_text(t.due);
        txt(g, meta, g_fonts.tiny, mixc(p.muted, p.faint, 0.35f), titleX, y + 28, maxW, 17, HA_LEFT, VA_MID);
        bool mhov = is_hover(HK_TODO_MENU, t.id);
        if (mhov) fill_round(g, cx + cw - 38, y + rowH / 2 - 15, 30, 30, 8, p.lineSoft);
        SolidBrush dotb(GC(mhov ? p.text : mixc(p.muted, p.faint, 0.3f)));
        for (int k = -1; k <= 1; k++) g.FillEllipse(&dotb, cx + cw - 23 - 1.7f, y + rowH / 2 + k * 5.2f - 1.7f, 3.4f, 3.4f);
        add_hot(cx + cw - 42, y + rowH / 2 - 18, 38, 36, HK_TODO_MENU, t.id);
        y += rowH;
    }
    g.Restore(st);
    float contentEnd = y + g_scroll[PAGE_TODAY];
    float maxS = std::max(0.f, contentEnd - (H - 14));
    g_scrollMax[PAGE_TODAY] = maxS;
    if (g_scroll[PAGE_TODAY] > maxS) { g_scroll[PAGE_TODAY] = maxS; InvalidateRect(g_main, nullptr, FALSE); }
}

/* ======================= 月历页 ======================= */
static void day_marks(const wstring& ds, bool& blue, bool& green, bool& amber) {
    blue = green = amber = false;
    for (const auto& t : g_todos) {
        if (t.due == ds) blue = true;
        else if (t.created.size() >= 10 && t.created.compare(0, 10, ds) == 0) blue = true;
        if (t.done && t.completedDate == ds) green = true;
    }
    for (const auto& m : g_memos) if (m.created.size() >= 10 && m.created.compare(0, 10, ds) == 0) amber = true;
}

static void nav_month(int dir) {
    int m = g_calM + dir, y = g_calY;
    if (m < 1) { m = 12; y--; } else if (m > 12) { m = 1; y++; }
    g_calM = m; g_calY = y;
    g_hoverKey.clear();
    InvalidateRect(g_main, nullptr, FALSE);
}
static void select_date(const wstring& ds, bool syncMonth) {
    g_selDate = ds;
    if (syncMonth) { int y, m, d; civil_from_days(days_of_date(ds), y, m, d); g_calY = y; g_calM = m; }
    g_scroll[PAGE_CALENDAR] = 0;
    g_hoverKey.clear();
    InvalidateRect(g_main, nullptr, FALSE);
}

static void paint_calendar(Graphics& g, float W, float H) {
    const Palette& p = g_pal;
    float cx = 228, cw = W - 228 - 34, right = cx + cw;
    txt(g, L"月历", g_fonts.h1, p.text, cx, 22, 200, 40);
    txt(g, L"有记录的日期会亮起小点，点某一天看当天详情", g_fonts.small, p.muted, cx, 63, 480, 20);
    // 工具栏
    float tbY = 44, tbH = 34;
    float todayX = right - 90;
    float nextX = todayX - 10 - 34;
    float titleW = 112, titleX = nextX - 6 - titleW;
    float prevX = titleX - 6 - 34;
    auto navBtn = [&](float bx, int dir, bool hov, int hot) {
        fill_round(g, bx, tbY, 34, tbH, 10, hov ? p.accentTint : p.card);
        stroke_round(g, bx, tbY, 34, tbH, 10, hov ? p.accent : p.border, hov ? 190 : 255, 1.f);
        draw_chevron(g, bx + 17, tbY + 17, 12, dir, hov ? p.accentDeep : p.textSoft, 1.8f);
        add_hot(bx, tbY, 34, tbH, hot);
    };
    navBtn(prevX, 0, is_hover(HK_CAL_PREV), HK_CAL_PREV);
    navBtn(nextX, 1, is_hover(HK_CAL_NEXT), HK_CAL_NEXT);
    txt(g, tw(g_calY) + L"年" + tw(g_calM) + L"月", g_fonts.card, p.text, titleX, tbY, titleW, tbH, HA_CENTER, VA_MID);
    bool thov = is_hover(HK_CAL_TODAY);
    fill_round(g, todayX, tbY, 90, tbH, 10, thov ? p.accentTint : p.card);
    stroke_round(g, todayX, tbY, 90, tbH, 10, thov ? p.accent : p.border, thov ? 190 : 255, 1.f);
    txt(g, L"回到今天", g_fonts.small, thov ? p.accentDeep : p.textSoft, todayX, tbY, 90, tbH, HA_CENTER, VA_MID);
    add_hot(todayX, tbY, 90, tbH, HK_CAL_TODAY);

    // 卡片区域
    float y0 = 104;
    float cardH = H - y0 - 22;
    float detailW = 300;
    float calW = cw - detailW - 18;
    // 月历卡
    fill_round(g, cx, y0, calW, cardH, 16, p.card);
    stroke_round(g, cx, y0, calW, cardH, 16, p.border, 255, 1.f);
    float pad = 18;
    float innerX = cx + pad, innerW = calW - pad * 2;
    float colW = innerW / 7;
    // 星期
    const wchar_t* wd[7] = { L"一", L"二", L"三", L"四", L"五", L"六", L"日" };
    float wkY = y0 + 14;
    for (int i = 0; i < 7; i++) {
        txt(g, wd[i], g_fonts.small, p.muted, innerX + i * colW, wkY, colW, 24, HA_CENTER, VA_MID);
    }
    float legendH = 34;
    float gridTop = wkY + 28;
    float gridBottom = y0 + cardH - legendH - 6;
    float rowH = (gridBottom - gridTop) / 6.f;
    int firstZ = days_from_civil(g_calY, g_calM, 1);
    int firstW = ((firstZ + 3) % 7 + 7) % 7;
    int todayZ = today_days();
    for (int i = 0; i < 42; i++) {
        int z = firstZ - firstW + i;
        int r = i / 7, c = i % 7;
        float cellX = innerX + c * colW + 2, cellY = gridTop + r * rowH + 2;
        float cw2 = colW - 4, ch2 = rowH - 4;
        int yy, mm, dd; civil_from_days(z, yy, mm, dd);
        wstring ds = date_from_days(z);
        bool outside = (yy != g_calY || mm != g_calM);
        bool selected = (ds == g_selDate);
        bool isToday = (z == todayZ);
        bool hov = is_hover(HK_CAL_DAY, z);
        int alpha = outside ? 92 : 255;
        if (selected) {
            fill_round(g, cellX, cellY, cw2, ch2, 11, p.accentTint, 255);
            stroke_round(g, cellX, cellY, cw2, ch2, 11, p.accent, 165, 1.6f);
        } else if (hov) {
            fill_round(g, cellX, cellY, cw2, ch2, 11, outside ? p.bg : mixc(p.card, p.bg, 0.85f), 255);
        }
        float numCx = cellX + 22, numCy = cellY + 20;
        if (isToday) {
            fill_round(g, numCx - 12.5f, numCy - 12.5f, 25, 25, 12.5f, p.accent, 255);
            txt(g, tw(dd), g_fonts.calB, p.onAccent, numCx - 16, numCy - 13, 32, 26, HA_CENTER, VA_MID);
        } else {
            txt(g, tw(dd), selected ? g_fonts.calB : g_fonts.cal, selected ? p.accentDeep : p.text, cellX + 8, cellY + 6, 40, 24, HA_LEFT, VA_MID, alpha);
        }
        bool blue, green, amber; day_marks(ds, blue, green, amber);
        float dx = cellX + 12, dy = cellY + ch2 - 13;
        float da = outside ? 110 : 255;
        if (blue) { SolidBrush b(GC(p.blue, da)); g.FillEllipse(&b, dx - 3.2f, dy - 3.2f, 6.4f, 6.4f); dx += 9.5f; }
        if (green) { SolidBrush b(GC(p.green, da)); g.FillEllipse(&b, dx - 3.2f, dy - 3.2f, 6.4f, 6.4f); dx += 9.5f; }
        if (amber) { SolidBrush b(GC(p.amber, da)); g.FillEllipse(&b, dx - 3.2f, dy - 3.2f, 6.4f, 6.4f); }
        add_hot(cellX, cellY, cw2, ch2, HK_CAL_DAY, z);
    }
    // 图例
    {
        struct Leg { const wchar_t* t; unsigned c; };
        const Leg legs[3] = { { L"待办（当天新增或计划在这天）", p.blue }, { L"完成过待办", p.green }, { L"写过备忘录", p.amber } };
        float total = 0;
        float tws[3], lws[3];
        for (int i = 0; i < 3; i++) { lws[i] = text_w(g, legs[i].t, g_fonts.tiny) - 3; tws[i] = 7 + 6 + lws[i]; total += tws[i] + (i ? 20 : 0); }
        float lx = innerX + (innerW - total) / 2.f, ly = y0 + cardH - legendH + 2;
        for (int i = 0; i < 3; i++) {
            SolidBrush b(GC(legs[i].c, 255));
            g.FillEllipse(&b, lx, ly + 7, 7.f, 7.f);
            txt(g, legs[i].t, g_fonts.tiny, p.muted, lx + 13, ly, lws[i] + 8, 20, HA_LEFT, VA_MID);
            lx += tws[i] + 20;
        }
    }

    // 详情卡
    float dx = cx + calW + 18;
    fill_round(g, dx, y0, detailW, cardH, 16, p.card);
    stroke_round(g, dx, y0, detailW, cardH, 16, p.border, 255, 1.f);
    int sy, sm, sd; civil_from_days(days_of_date(g_selDate), sy, sm, sd);
    int curY; { int cm, cd; civil_from_days(today_days(), curY, cm, cd); }
    wstring dTitle = (sy != curY ? tw(sy) + L"年" : L"") + tw(sm) + L"月" + tw(sd) + L"日";
    txt(g, dTitle, g_fonts.dateBig, p.text, dx + 16, y0 + 12, detailW - 32 - 52, 32, HA_LEFT, VA_MID);
    txt(g, weekday_full(g_selDate), g_fonts.small, p.muted, dx + 16, y0 + 44, 200, 18, HA_LEFT, VA_MID);
    wstring rel = rel_day(g_selDate);
    if (!rel.empty()) {
        float pw = pill_w(g, rel, g_fonts.small, 9);
        fill_round(g, dx + detailW - 16 - pw, y0 + 16, pw, 22, 11, p.accentSoft);
        txt(g, rel, g_fonts.small, p.accentDeep, dx + detailW - 16 - pw, y0 + 16, pw, 22, HA_CENTER, VA_MID);
    }
    stroke_line(g, dx + 16, y0 + 68, dx + detailW - 16, y0 + 68, p.lineSoft, 255, 1.f);

    // 数据分组
    wstring ds = g_selDate;
    vector<const Todo*> planned, addedOther, doneCross;
    vector<const Memo*> dayMemos;
    for (const auto& t : g_todos) {
        if (t.due == ds) planned.push_back(&t);
        else if (t.created.size() >= 10 && t.created.compare(0, 10, ds) == 0) addedOther.push_back(&t);
        if (t.done && t.completedDate == ds && t.due != ds) doneCross.push_back(&t);
    }
    for (const auto& m : g_memos) if (m.created.size() >= 10 && m.created.compare(0, 10, ds) == 0) dayMemos.push_back(&m);
    std::sort(planned.begin(), planned.end(), [](const Todo* a, const Todo* b) {
        if (a->done != b->done) return !a->done;
        if (a->created != b->created) return a->created < b->created;
        return a->id < b->id;
    });
    std::sort(addedOther.begin(), addedOther.end(), [](const Todo* a, const Todo* b) { return a->created != b->created ? a->created < b->created : a->id < b->id; });
    std::sort(doneCross.begin(), doneCross.end(), [](const Todo* a, const Todo* b) { return a->completedTs != b->completedTs ? a->completedTs < b->completedTs : a->id < b->id; });

    GraphicsState st = g.Save();
    g.SetClip(RectF(dx + 2, y0 + 72, detailW - 4, cardH - 78));
    float bx = dx + 16, bw = detailW - 32;
    float y = y0 + 78 - g_scroll[PAGE_CALENDAR];
    auto group_head = [&](const wstring& title, int cnt) {
        txt(g, title, g_fonts.smallB, p.muted, bx, y, bw - 34, 20, HA_LEFT, VA_MID);
        float twd = text_w(g, title, g_fonts.smallB) - 3.f;
        wstring cs = tw(cnt);
        float pw = pill_w(g, cs, g_fonts.tiny, 7);
        fill_round(g, bx + twd + 7, y + 2, pw, 17, 8.5f, p.lineSoft);
        txt(g, cs, g_fonts.tiny, p.muted, bx + twd + 7, y + 2, pw, 17, HA_CENTER, VA_MID);
        y += 26;
    };
    bool any = false;
    if (!planned.empty()) {
        any = true; group_head(L"当天待办", (int)planned.size());
        for (const Todo* tp : planned) {
            const Todo& t = *tp;
            wstring meta; bool warn = false;
            if (t.done) {
                if (t.completedDate == ds) meta = hm_from_ts(t.completedTs) + L" 完成";
                else meta = md_text(t.completedDate) + L" " + hm_from_ts(t.completedTs) + L" 完成";
            } else if (ds < g_today) { meta = L"未完成 · 已过期 " + tw(today_days() - days_of_date(ds)) + L" 天"; warn = true; }
            else if (ds > g_today) meta = L"计划在这一天完成";
            float textW2 = bw - 28;
            float th = std::max(22.f, text_h(g, t.text, g_fonts.bodyS, textW2, true));
            float rowH = th + (meta.empty() ? 0 : 17) + 9;
            bool chov = is_hover(HK_DETAIL_CHECK, t.id);
            draw_circle_check(g, bx + 9, y + 11, 9.f, t.done, chov ? p.green : mixc(p.faint, p.muted, 0.35f), p.green, 0xFFFFFF, 1.6f);
            add_hot(bx - 3, y, 26, 26, HK_DETAIL_CHECK, t.id);
            txt(g, t.text, g_fonts.bodyS, t.done ? p.done : p.text, bx + 28, y, textW2, th, HA_LEFT, VA_TOP, 255, true, true);
            if (t.done) {
                float lw = std::min(text_w(g, t.text, g_fonts.bodyS) - 4.f, textW2 - 4.f);
                if (lw > 4) stroke_line(g, bx + 29, y + 12.5f, bx + 29 + lw, y + 12.5f, mixc(p.done, p.bg, 0.22f), 255, 1.3f);
            }
            if (!meta.empty()) txt(g, meta, g_fonts.tiny, warn ? p.danger : p.muted, bx + 28, y + th + 1, textW2, 16, HA_LEFT, VA_MID);
            y += rowH;
        }
        y += 8;
    }
    if (!addedOther.empty()) {
        any = true; group_head(L"当天新增 · 安排在别的日期", (int)addedOther.size());
        for (const Todo* tp : addedOther) {
            const Todo& t = *tp;
            float textW2 = bw - 26;
            float th = std::max(22.f, text_h(g, t.text, g_fonts.bodyS, textW2, true));
            SolidBrush b(GC(p.blue, 255));
            g.FillEllipse(&b, bx + 4.5f, y + 7.5f, 7.5f, 7.5f);
            txt(g, t.text, g_fonts.bodyS, p.text, bx + 26, y, textW2, th, HA_LEFT, VA_TOP, 255, true, true);
            txt(g, L"安排在 " + md_text(t.due) + L"（" + weekday_short(t.due) + L"）", g_fonts.tiny, p.muted, bx + 26, y + th + 1, textW2, 16, HA_LEFT, VA_MID);
            y += th + 24;
        }
        y += 8;
    }
    if (!doneCross.empty()) {
        any = true; group_head(L"当天完成 · 跨日补完", (int)doneCross.size());
        for (const Todo* tp : doneCross) {
            const Todo& t = *tp;
            float textW2 = bw - 26;
            float th = std::max(22.f, text_h(g, t.text, g_fonts.bodyS, textW2, true));
            draw_circle_check(g, bx + 8.5f, y + 11, 8.5f, true, p.green, p.green, 0xFFFFFF, 1.6f);
            txt(g, t.text, g_fonts.bodyS, p.text, bx + 26, y, textW2, th, HA_LEFT, VA_TOP, 255, true, true);
            txt(g, L"原计划 " + md_text(t.due) + L" · " + hm_from_ts(t.completedTs) + L" 完成", g_fonts.tiny, p.muted, bx + 26, y + th + 1, textW2, 16, HA_LEFT, VA_MID);
            y += th + 24;
        }
        y += 8;
    }
    if (!dayMemos.empty()) {
        any = true; group_head(L"当天备忘录", (int)dayMemos.size());
        for (const Memo* mp : dayMemos) {
            const Memo& m = *mp;
            float th = std::max(22.f, text_h(g, m.text, g_fonts.bodyS, bw - 24, true));
            float bh = th + 18;
            fill_round(g, bx, y, bw, bh, 10, p.bg);
            stroke_round(g, bx, y, bw, bh, 10, p.line, 200, 1.f);
            txt(g, m.text, g_fonts.bodyS, p.textSoft, bx + 12, y + 8, bw - 24, th, HA_LEFT, VA_TOP, 255, true, true);
            y += bh + 8;
        }
    }
    if (!any) {
        txt(g, L"这一天没有留下记录。", g_fonts.small, p.muted, bx, y0 + 110, bw, 24, HA_CENTER, VA_MID);
        y = y0 + 140;
    }
    g.Restore(st);
    float contentEnd = y + g_scroll[PAGE_CALENDAR];
    float visBottom = y0 + cardH - 10;
    float maxS = std::max(0.f, contentEnd - visBottom);
    g_scrollMax[PAGE_CALENDAR] = maxS;
    if (g_scroll[PAGE_CALENDAR] > maxS) { g_scroll[PAGE_CALENDAR] = maxS; InvalidateRect(g_main, nullptr, FALSE); }
}

/* ======================= 备忘录页 ======================= */
static float memo_edit_y() { return 104 + 8 - g_scroll[PAGE_MEMOS] + 32; }

static void paint_memos(Graphics& g, float W, float H) {
    const Palette& p = g_pal;
    float cx = 228, cw = W - 228 - 34, right = cx + cw;
    txt(g, L"备忘录", g_fonts.h1, p.text, cx, 22, 300, 40);
    txt(g, L"长期目标、不着急的事，随手记在这里", g_fonts.small, p.muted, cx, 63, 460, 20);
    if (!g_memoComposerOpen) {
        float bw = 140, bx = right - bw, by = 40, bh = 36;
        bool hov = is_hover(HK_MEMO_ADD);
        fill_round(g, bx, by, bw, bh, 10, hov ? p.accentDeep : p.accent);
        txt(g, L"＋ 新建备忘录", g_fonts.btn, p.onAccent, bx, by, bw, bh, HA_CENTER, VA_MID);
        add_hot(bx, by, bw, bh, HK_MEMO_ADD);
    }
    float y0 = 100;
    GraphicsState st = g.Save();
    g.SetClip(RectF(cx - 10, y0, cw + 20, H - y0 - 6));
    float yc = y0 + 8 - g_scroll[PAGE_MEMOS];
    float listBottom = 0;

    if (g_memoComposerOpen) {
        float ch = 152;
        fill_round(g, cx, yc, cw, ch, 14, p.card);
        stroke_round(g, cx, yc, cw, ch, 14, mixc(p.border, p.accent, 0.45f), 255, 1.2f);
        txt(g, L"写点什么…… 长期目标、不着急的事都可以", g_fonts.tiny, mixc(p.muted, p.faint, 0.3f), cx + 18, yc + 11, cw - 36, 16, HA_LEFT, VA_MID);
        // EDIT 位于 (cx+14, yc+32, cw-28, 70)
        txt(g, L"会记录在 " + md_text(g_today), g_fonts.tiny, p.muted, cx + 18, yc + 116, 220, 22, HA_LEFT, VA_MID);
        float saveW = 68, saveX = cx + cw - 16 - saveW, by = yc + 112, bh = 30;
        bool shov = is_hover(HK_MEMO_SAVE);
        fill_round(g, saveX, by, saveW, bh, 9, shov ? p.accentDeep : p.accent);
        txt(g, L"保存", g_fonts.smallB, p.onAccent, saveX, by, saveW, bh, HA_CENTER, VA_MID);
        add_hot(saveX, by, saveW, bh, HK_MEMO_SAVE);
        float cancelW = 60, cancelX = saveX - 8 - cancelW;
        bool chov = is_hover(HK_MEMO_CANCEL);
        fill_round(g, cancelX, by, cancelW, bh, 9, chov ? p.lineSoft : p.bg);
        stroke_round(g, cancelX, by, cancelW, bh, 9, p.border, 255, 1.f);
        txt(g, L"取消", g_fonts.small, chov ? p.text : p.textSoft, cancelX, by, cancelW, bh, HA_CENTER, VA_MID);
        add_hot(cancelX, by, cancelW, bh, HK_MEMO_CANCEL);
        yc += ch + 14;
    } else {
        bool hov = is_hover(HK_MEMO_ADD);
        fill_round(g, cx, yc, cw, 52, 14, p.card, hov ? 255 : 140);
        stroke_dash_round(g, cx, yc, cw, 52, 14, hov ? p.accent : mixc(p.faint, p.card, 0.25f), hov ? 190 : 255, 1.3f);
        txt(g, L"＋ 写一条备忘录……", g_fonts.bodyS, hov ? p.accentDeep : p.muted, cx, yc, cw, 52, HA_CENTER, VA_MID);
        add_hot(cx, yc, cw, 52, HK_MEMO_ADD);
        yc += 52 + 14;
    }

    // 排序：置顶优先，其次创建时间新的在前
    vector<const Memo*> sorted;
    for (const auto& m : g_memos) sorted.push_back(&m);
    std::sort(sorted.begin(), sorted.end(), [](const Memo* a, const Memo* b) {
        if (a->pinned != b->pinned) return a->pinned;
        if (a->created != b->created) return a->created > b->created;
        return a->id > b->id;
    });

    float gap = 14, colW = (cw - gap) / 2, padX = 16;
    float colY[2] = { yc, yc };
    for (const Memo* mp : sorted) {
        const Memo& m = *mp;
        float textW2 = colW - padX * 2;
        float th = text_h(g, m.text, g_fonts.bodyS, textW2, true);
        if (th > 260) th = 260;
        float ch = 14 + th + 8 + 24 + 10;
        if (ch < 82) ch = 82;
        int col = (colY[0] <= colY[1]) ? 0 : 1;
        float x = cx + col * (colW + gap), y = colY[col];
        RF card = { x, y, x + colW, y + ch };
        bool chov = is_hover(HK_MEMO_CARD, m.id);
        if (m.pinned) {
            fill_round(g, x, y, colW, ch, 14, p.accentTint);
            stroke_round(g, x, y, colW, ch, 14, chov ? p.accent : mixc(p.accent, p.card, 0.68f), chov ? 200 : 255, 1.2f);
            fill_round(g, x + 0.5f, y + 16, 3.2f, ch - 32, 1.6f, p.accent);
        } else {
            fill_round(g, x, y, colW, ch, 14, p.card);
            stroke_round(g, x, y, colW, ch, 14, chov ? mixc(p.border, p.accent, 0.55f) : p.border, 255, 1.f);
        }
        float tx = x + padX + (m.pinned ? 4 : 0);
        float tw2 = colW - padX * 2 - (m.pinned ? 4 : 0);
        txt(g, m.text, g_fonts.bodyS, p.text, tx, y + 12, tw2, th, HA_LEFT, VA_TOP, 255, true, true);
        // 底部：置顶标签 + 日期
        float fy = y + ch - 30, fh = 22;
        float lx = x + padX + (m.pinned ? 4 : 0);
        if (m.pinned) {
            float pw = pill_w(g, L"置顶", g_fonts.tiny, 7);
            fill_round(g, lx, fy + 2, pw, 18, 9, p.accentSoft);
            txt(g, L"置顶", g_fonts.tiny, p.accentDeep, lx, fy + 2, pw, 18, HA_CENTER, VA_MID);
            lx += pw + 6;
        }
        wstring dateTxt = m.created.size() >= 10 ? md_text(m.created.substr(0, 10)) + L" 记录" : L"";
        txt(g, dateTxt, g_fonts.tiny, p.muted, lx, fy, 110, fh, HA_LEFT, VA_MID);
        // 卡片整体热区先添加（在底部操作按钮之下，保证按钮优先命中）
        add_hot(card.l, card.t, card.r - card.l, card.b - card.t, HK_MEMO_CARD, m.id);
        // 右下操作
        float ax = x + colW - padX + 4;
        auto action = [&](const wstring& label, int kind, unsigned hoverCol, unsigned normalCol) {
            float lw = text_w(g, label, g_fonts.small) - 4;
            float rx = ax - lw;
            bool hov = is_hover(kind, m.id);
            txt(g, label, g_fonts.small, hov ? hoverCol : normalCol, rx, fy, lw + 6, fh, HA_LEFT, VA_MID);
            add_hot(rx - 4, fy - 2, lw + 10, fh + 4, kind, m.id);
            ax = rx - 10;
        };
        action(L"删除", HK_MEMO_DEL, p.danger, p.muted);
        action(L"编辑", HK_MEMO_EDIT, p.accentDeep, p.muted);
        action(m.pinned ? L"取消置顶" : L"置顶", HK_MEMO_PIN, p.accentDeep, p.muted);
        colY[col] = y + ch + gap;
    }
    listBottom = std::max(colY[0], colY[1]);
    g.Restore(st);
    float contentEnd = listBottom + g_scroll[PAGE_MEMOS];
    float maxS = std::max(0.f, contentEnd - (H - 12));
    g_scrollMax[PAGE_MEMOS] = maxS;
    if (g_scroll[PAGE_MEMOS] > maxS) { g_scroll[PAGE_MEMOS] = maxS; InvalidateRect(g_main, nullptr, FALSE); }
}

/* ======================= 设置页 ======================= */
static wstring g_wePathCache;
static bool g_weRunningCache = false;
static ULONGLONG g_weCheckedAt = 0;
static void refresh_we_cache() {
    ULONGLONG now = GetTickCount64();
    if (g_weCheckedAt == 0 || now - g_weCheckedAt > 4000) {
        bool running = false;
        g_wePathCache = we_detect_path(&running);
        g_weRunningCache = running;
        g_weCheckedAt = now;
    }
}

static void draw_toggle_row(Graphics& g, float x, float y, float w, const wstring& name, const wstring& desc, bool on, int toggleId) {
    const Palette& p = g_pal;
    txt(g, name, g_fonts.bodyB, p.text, x, y, w - 64, 24, HA_LEFT, VA_MID);
    float dh = text_h(g, desc, g_fonts.tiny, w - 64, true);
    txt(g, desc, g_fonts.tiny, p.muted, x, y + 23, w - 64, dh + 2, HA_LEFT, VA_TOP, 255, true, false);
    bool hov = is_hover(HK_SET_TOGGLE, toggleId);
    draw_switch(g, x + w - 46, y + 1, 46, 24, on, p.accent, hov ? mixc(p.faint, p.muted, 0.3f) : p.faint, p.card);
    add_hot(x + w - 56, y - 4, 66, 34, HK_SET_TOGGLE, toggleId);
}
static void draw_divider(Graphics& g, float x, float y, float w) {
    stroke_line(g, x, y, x + w, y, g_pal.lineSoft, 255, 1.f);
}

static void paint_settings(Graphics& g, float W, float H) {
    refresh_we_cache();
    const Palette& p = g_pal;
    float cx = 228, cw = W - 228 - 34;
    txt(g, L"设置", g_fonts.h1, p.text, cx, 22, 200, 40);
    txt(g, L"外观、挂件、快捷录入与本地数据", g_fonts.small, p.muted, cx, 63, 480, 20);
    float y0 = 98;
    float cardW = std::min(cw, 780.f), padX = 20, innerW = cardW - padX * 2;
    GraphicsState st = g.Save();
    g.SetClip(RectF(cx - 10, y0, cw + 20, H - y0 - 6));
    float yc = y0 + 6 - g_scroll[PAGE_SETTINGS];
    float x = cx;

    /* ---------- 卡片 1：外观 ---------- */
    {
        float h1 = 286;
        fill_round(g, x, yc, cardW, h1, 16, p.card);
        stroke_round(g, x, yc, cardW, h1, 16, p.border, 255, 1.f);
        txt(g, L"外观", g_fonts.bodyB, p.text, x + padX, yc + 16, 200, 22, HA_LEFT, VA_MID);
        // 主题配色
        txt(g, L"主题配色", g_fonts.body, p.text, x + padX, yc + 46, 200, 20, HA_LEFT, VA_MID);
        txt(g, L"选一个喜欢的基调，主界面和桌面挂件都会一起变色", g_fonts.tiny, p.muted, x + padX, yc + 66, innerW, 16, HA_LEFT, VA_MID);
        const auto& presets = theme_presets();
        float gap = 10, pcW = (innerW - gap * 4) / 5, py = yc + 90, pcH = 74;
        for (int i = 0; i < (int)presets.size(); i++) {
            const auto& pr = presets[i];
            bool sel = (g_set.theme == pr.id);
            bool hov = is_hover(HK_SET_PRESET, i);
            float px = x + padX + i * (pcW + gap);
            fill_round(g, px, py, pcW, pcH, 12, sel ? p.accentTint : p.bg);
            stroke_round(g, px, py, pcW, pcH, 12, sel ? p.accent : (hov ? mixc(p.border, p.accent, 0.55f) : p.border), 255, sel ? 1.8f : 1.f);
            // 三色圆点
            unsigned dots[3] = { pr.accent, pr.deep, mixc(pr.accent, 0xFFFFFF, 0.55f) };
            for (int k = 0; k < 3; k++) {
                SolidBrush b(GC(dots[k], 255));
                g.FillEllipse(&b, px + 12 + k * 15, py + 12, 11.f, 11.f);
            }
            txt(g, pr.name, g_fonts.bodyB, sel ? p.accentDeep : p.text, px + 11, py + 30, pcW - 18, 22, HA_LEFT, VA_MID);
            txt(g, pr.tag, g_fonts.tiny, p.muted, px + 11, py + 52, pcW - 16, 16, HA_LEFT, VA_MID);
            add_hot(px, py, pcW, pcH, HK_SET_PRESET, 0, i);
        }
        // 自定义主色
        float cy2 = yc + 180;
        txt(g, L"自定义主色", g_fonts.body, p.text, x + padX, cy2, 110, 30, HA_LEFT, VA_MID);
        bool showSw = is_hover(HK_SET_COLOR);
        fill_round(g, x + 138, cy2 + 4, 22, 22, 7, p.accent);
        stroke_round(g, x + 138, cy2 + 4, 22, 22, 7, showSw ? p.text : p.border, 255, 1.f);
        txt(g, hex_from_rgb(p.accent), g_fonts.bodyS, p.textSoft, x + 168, cy2, 84, 30, HA_LEFT, VA_MID);
        float cbX = x + 252, cbW = 108, cbH = 30, cbY = cy2;
        fill_round(g, cbX, cbY, cbW, cbH, 9, showSw ? p.accentTint : p.bg);
        stroke_round(g, cbX, cbY, cbW, cbH, 9, showSw ? p.accent : p.border, 255, 1.f);
        txt(g, L"选择颜色…", g_fonts.small, showSw ? p.accentDeep : p.textSoft, cbX, cbY, cbW, cbH, HA_CENTER, VA_MID);
        add_hot(cbX, cbY, cbW, cbH, HK_SET_COLOR);
        add_hot(x + 136, cy2 + 2, 226, 26, HK_SET_COLOR); // 圆点与色值区域也可点击
        if (!g_set.accent.empty()) {
            float rx = cbX + cbW + 14;
            bool rh = is_hover(HK_SET_COLOR_RESET);
            txt(g, L"恢复预设色", g_fonts.small, rh ? p.accentDeep : p.muted, rx, cy2, 100, 30, HA_LEFT, VA_MID);
            add_hot(rx - 2, cy2, 90, 30, HK_SET_COLOR_RESET);
        }
        draw_divider(g, x + padX, yc + 220, innerW);
        // 明暗模式
        float my = yc + 234;
        txt(g, L"明暗模式", g_fonts.body, p.text, x + padX, my, 120, 34, HA_LEFT, VA_MID);
        const wchar_t* modes[3] = { L"浅色", L"深色", L"跟随系统" };
        const wchar_t* mvals[3] = { L"light", L"dark", L"system" };
        float segW = 78, segH = 34, segX = x + cardW - padX - (segW * 3 + 6), segY = my;
        fill_round(g, segX, segY, segW * 3 + 6, segH, 10, p.bg);
        stroke_round(g, segX, segY, segW * 3 + 6, segH, 10, p.border, 255, 1.f);
        for (int i = 0; i < 3; i++) {
            bool sel = (g_set.mode == mvals[i]);
            float sx = segX + 3 + i * segW, sw = segW, sy2 = segY + 3, sh2 = segH - 6;
            bool hov = is_hover(HK_SET_MODE, 0, i);
            if (sel) fill_round(g, sx, sy2, sw, sh2, 8, p.accent);
            else if (hov) fill_round(g, sx, sy2, sw, sh2, 8, p.lineSoft);
            txt(g, modes[i], sel ? g_fonts.smallB : g_fonts.small, sel ? p.onAccent : p.textSoft, sx, sy2, sw, sh2, HA_CENTER, VA_MID);
            add_hot(sx, segY, sw, segH, HK_SET_MODE, 0, i);
        }
    }
    yc += 286 + 14;

    /* ---------- 卡片 2：桌面挂件 ---------- */
    {
        float h2 = 382;
        fill_round(g, x, yc, cardW, h2, 16, p.card);
        stroke_round(g, x, yc, cardW, h2, 16, p.border, 255, 1.f);
        draw_toggle_row(g, x + padX, yc + 16, innerW, L"桌面挂件", L"在桌面上显示待办挂件，只显示今天和已过期未完成的事，可以直接在挂件上勾选", g_set.showWidget, TG_WIDGET);
        draw_divider(g, x + padX, yc + 78, innerW);
        float ly = yc + 90;
        txt(g, L"挂件层级", g_fonts.body, p.text, x + padX, ly, 220, 22, HA_LEFT, VA_MID);
        txt(g, L"随时可以在挂件右键菜单里切换", g_fonts.tiny, p.muted, x + padX, ly + 20, 320, 16, HA_LEFT, VA_MID);
        float oy = ly + 44, oh = 66, ow = (innerW - 12) / 2;
        const wchar_t* levelName[2] = { L"始终置顶", L"贴到桌面" };
        const wchar_t* levelDesc[2] = { L"浮在所有窗口上方，随时能看见", L"待在桌面层，普通窗口会盖住它，可直接操作" };
        for (int i = 0; i < 2; i++) {
            bool sel = (g_set.widgetLevel == i);
            bool hov = is_hover(HK_SET_LEVEL, i);
            float ox = x + padX + i * (ow + 12);
            fill_round(g, ox, oy, ow, oh, 12, sel ? p.accentTint : p.bg);
            stroke_round(g, ox, oy, ow, oh, 12, sel ? p.accent : (hov ? mixc(p.border, p.accent, 0.55f) : p.border), 255, sel ? 1.8f : 1.f);
            float rcx = ox + 22, rcy = oy + 23;
            if (sel) {
                SolidBrush b(GC(p.accent, 255)); g.FillEllipse(&b, rcx - 8, rcy - 8, 16.f, 16.f);
                SolidBrush w(GC(p.onAccent, 255)); g.FillEllipse(&w, rcx - 3, rcy - 3, 6.f, 6.f);
            } else {
                Pen pen(GC(p.faint, 255), 1.6f); g.DrawEllipse(&pen, rcx - 8, rcy - 8, 16.f, 16.f);
            }
            txt(g, levelName[i], g_fonts.bodyB, sel ? p.accentDeep : p.text, ox + 40, oy + 10, ow - 46, 24, HA_LEFT, VA_MID);
            txt(g, levelDesc[i], g_fonts.tiny, p.muted, ox + 40, oy + 35, ow - 48, 20, HA_LEFT, VA_MID);
            add_hot(ox, oy, ow, oh, HK_SET_LEVEL, 0, i);
        }
        draw_divider(g, x + padX, yc + 220, innerW);
        float ty = yc + 234;
        txt(g, L"透明度", g_fonts.body, p.text, x + padX, ty, 120, 22, HA_LEFT, VA_MID);
        txt(g, tw(g_set.widgetOpacity) + L"%", g_fonts.bodyB, p.accentDeep, x + cardW - padX - 70, ty, 70, 22, HA_RIGHT, VA_MID);
        float trX = x + padX + 10, trW = innerW - 20, trY = ty + 40;
        g_opacityTrack = { trX - 6, trY - 8, trX + trW + 6, trY + 24 };
        fill_round(g, trX, trY, trW, 6, 3, mixc(p.line, p.faint, 0.4f));
        float t = (g_set.widgetOpacity - 40) / 60.f;
        float fillW = trW * t;
        if (fillW > 2) fill_round(g, trX, trY, fillW, 6, 3, p.accent);
        float kx = trX + fillW, ky = trY + 3;
        SolidBrush sh(GC(0x000000, 30)); g.FillEllipse(&sh, kx - 9, ky - 7.5f, 18.f, 18.f);
        SolidBrush kb(GC(p.card, 255)); g.FillEllipse(&kb, kx - 9, ky - 9, 18.f, 18.f);
        Pen kp(GC(p.accent, 255), 2.4f); g.DrawEllipse(&kp, kx - 9, ky - 9, 18.f, 18.f);
        txt(g, L"40%", g_fonts.tiny, p.muted, trX - 4, trY + 14, 50, 16, HA_LEFT, VA_MID);
        txt(g, L"100%", g_fonts.tiny, p.muted, trX + trW - 44, trY + 14, 48, 16, HA_RIGHT, VA_MID);
        add_hot(trX - 6, trY - 12, trW + 12, 30, HK_SET_OPACITY);
        draw_divider(g, x + padX, yc + 310, innerW);
        // 显示条数：默认 5 条，可调 3~8 条；只放在设置里，挂件卡片上不出现任何设置控件
        float ry = yc + 324;
        txt(g, L"挂件显示条数", g_fonts.body, p.text, x + padX, ry, 180, 22, HA_LEFT, VA_MID);
        txt(g, L"3–8 条，默认 5 条；超出可在挂件上用滚轮查看", g_fonts.tiny, p.muted, x + padX, ry + 21, std::max(120.f, innerW - 140), 16, HA_LEFT, VA_MID);
        float stepBtn = 30, valW = 46, stepGap = 6;
        float ctrlW = stepBtn * 2 + valW + stepGap * 2;
        float sx = x + cardW - padX - ctrlW, sy = ry - 4;
        bool canMinus = g_set.widgetRows > WIDGET_ROWS_MIN;
        bool hm = canMinus && is_hover(HK_SET_ROWS, 0, 0);
        fill_round(g, sx, sy, stepBtn, stepBtn, 9, hm ? p.accentTint : p.bg);
        stroke_round(g, sx, sy, stepBtn, stepBtn, 9, hm ? p.accent : p.border, 255, 1.f);
        stroke_line(g, sx + 9, sy + stepBtn / 2, sx + stepBtn - 9, sy + stepBtn / 2, canMinus ? (hm ? p.accentDeep : p.textSoft) : p.faint, 255, 1.6f);
        add_hot(sx, sy, stepBtn, stepBtn, HK_SET_ROWS, 0, 0);
        txt(g, tw(g_set.widgetRows) + L" 条", g_fonts.bodyB, p.accentDeep, sx + stepBtn + stepGap, sy, valW, stepBtn, HA_CENTER, VA_MID);
        float px = sx + stepBtn + stepGap + valW + stepGap;
        bool canPlus = g_set.widgetRows < WIDGET_ROWS_MAX;
        bool hp = canPlus && is_hover(HK_SET_ROWS, 0, 1);
        fill_round(g, px, sy, stepBtn, stepBtn, 9, hp ? p.accentTint : p.bg);
        stroke_round(g, px, sy, stepBtn, stepBtn, 9, hp ? p.accent : p.border, 255, 1.f);
        draw_plus(g, px + stepBtn / 2, sy + stepBtn / 2, 11, canPlus ? (hp ? p.accentDeep : p.textSoft) : p.faint, 1.6f);
        add_hot(px, sy, stepBtn, stepBtn, HK_SET_ROWS, 0, 1);
    }
    yc += 382 + 14;

    /* ---------- 卡片 3：壁纸联动 ---------- */
    {
        float blockX = x + padX, blockW = innerW;
        float descW = blockW - 64;
        wstring d1 = L"开启后，贴到桌面时挂件待在桌面层（壁纸之上、普通窗口之下），可直接勾选、拖动和右键；关闭则退回始终置顶。";
        wstring d2 = L"开启后，挂件右键菜单和下方按钮都可暂停 / 继续动态壁纸或切到下一张（调用 Wallpaper Engine 官方命令，不常驻、不联网）。";
        wstring d3 = L"默认关闭。开启后点下方按钮，会短暂隐藏日迹并截一次屏，取当前壁纸最显眼的颜色生成整套配色；平时不截屏。";
        float hd1 = text_h(g, d1, g_fonts.tiny, descW, true);
        float hd2 = text_h(g, d2, g_fonts.tiny, descW, true);
        float hd3 = text_h(g, d3, g_fonts.tiny, descW, true);
        bool weFound = !g_wePathCache.empty();
        float h3 = 304 + hd1 + hd2 + hd3;
        fill_round(g, x, yc, cardW, h3, 16, p.card);
        stroke_round(g, x, yc, cardW, h3, 16, p.border, 255, 1.f);
        float cy3 = yc + 16;
        txt(g, L"壁纸联动", g_fonts.bodyB, p.text, blockX, cy3, 200, 22, HA_LEFT, VA_MID);
        txt(g, L"与 Wallpaper Engine 配合；没安装也不影响其他功能", g_fonts.tiny, p.muted, blockX, cy3 + 22, 460, 16, HA_LEFT, VA_MID);
        cy3 += 48;
        // 状态
        if (weFound) {
            SolidBrush b(GC(p.green, 255)); g.FillEllipse(&b, blockX, cy3 + 6, 8.f, 8.f);
            wstring st = L"已检测到 Wallpaper Engine" + wstring(g_weRunningCache ? L"（运行中）" : L"（未运行）");
            txt(g, st, g_fonts.small, p.textSoft, blockX + 14, cy3, blockW - 14, 20, HA_LEFT, VA_MID);
            txt(g, g_wePathCache, g_fonts.tiny, p.muted, blockX + 14, cy3 + 19, blockW - 14, 16, HA_LEFT, VA_MID);
        } else {
            SolidBrush b(GC(p.faint, 255)); g.FillEllipse(&b, blockX, cy3 + 6, 8.f, 8.f);
            txt(g, L"未检测到 Wallpaper Engine（挂件本身不受影响）", g_fonts.small, p.muted, blockX + 14, cy3, blockW - 14, 20, HA_LEFT, VA_MID);
            txt(g, L"安装并运行过 Wallpaper Engine 后，重新打开本页即可识别", g_fonts.tiny, p.muted, blockX + 14, cy3 + 19, blockW - 14, 16, HA_LEFT, VA_MID);
        }
        cy3 += 44;
        draw_divider(g, blockX, cy3 - 4, blockW);
        cy3 += 6;
        draw_toggle_row(g, blockX, cy3, blockW, L"桌面共处", d1, g_set.wpCoexist, TG_WP_COEXIST);
        cy3 += 24 + hd1 + 16;
        draw_toggle_row(g, blockX, cy3, blockW, L"壁纸控制", d2, g_set.wpControl, TG_WP_CONTROL);
        cy3 += 24 + hd2 + 6;
        // 测试按钮：暂停 / 继续 / 下一张
        if (g_set.wpControl) {
            const wchar_t* btns[3] = { L"暂停壁纸", L"继续壁纸", L"下一张壁纸" };
            float bx = blockX;
            for (int i = 0; i < 3; i++) {
                float bw = i == 2 ? 98.f : 84.f;
                bool hov = weFound && is_hover(HK_SET_WE_TEST, 0, i);
                fill_round(g, bx, cy3, bw, 28, 8, hov ? p.accentTint : p.bg);
                stroke_round(g, bx, cy3, bw, 28, 8, hov ? p.accent : p.border, 255, 1.f);
                txt(g, btns[i], g_fonts.small, weFound ? (hov ? p.accentDeep : p.textSoft) : p.faint, bx, cy3, bw, 28, HA_CENTER, VA_MID);
                add_hot(bx, cy3, bw, 28, HK_SET_WE_TEST, 0, i);
                bx += bw + 8;
            }
        }
        cy3 += 34 + 8;
        draw_toggle_row(g, blockX, cy3, blockW, L"壁纸吸色", d3, g_set.wpPick, TG_WP_PICK);
        cy3 += 24 + hd3 + 6;
        // 取色按钮
        {
            float bw = 142, bh = 32;
            bool on = g_set.wpPick;
            bool hov = is_hover(HK_SET_BTN, BTN_WP_PICK);
            fill_round(g, blockX, cy3, bw, bh, 9, on ? (hov ? p.accentDeep : p.accent) : p.bg);
            stroke_round(g, blockX, cy3, bw, bh, 9, on ? (hov ? p.accentDeep : p.accent) : p.border, 255, 1.f);
            txt(g, L"从当前壁纸取色", on ? g_fonts.btn : g_fonts.smallB, on ? p.onAccent : p.faint, blockX, cy3, bw, bh, HA_CENTER, VA_MID);
            add_hot(blockX, cy3, bw, bh, HK_SET_BTN, BTN_WP_PICK);
            txt(g, on ? L"取到的颜色会设为「自定义主色」，可随时在「外观」里改回预设" : L"打开上方「壁纸吸色」开关后可用",
                g_fonts.tiny, p.muted, blockX + bw + 12, cy3, blockW - bw - 12, bh, HA_LEFT, VA_MID);
        }
        yc += h3 + 14;
    }

    /* ---------- 卡片 4：启动与托盘 ---------- */
    {
        float h4 = 186;
        fill_round(g, x, yc, cardW, h4, 16, p.card);
        stroke_round(g, x, yc, cardW, h4, 16, p.border, 255, 1.f);
        txt(g, L"启动与托盘", g_fonts.bodyB, p.text, x + padX, yc + 16, 200, 22, HA_LEFT, VA_MID);
        draw_toggle_row(g, x + padX, yc + 50, innerW, L"开机自动启动", L"登录 Windows 后自动启动日迹并恢复桌面挂件（默认关闭）", g_set.autostart, TG_AUTOSTART);
        draw_divider(g, x + padX, yc + 104, innerW);
        txt(g, L"关闭主窗口时", g_fonts.bodyB, p.text, x + padX, yc + 114, 220, 24, HA_LEFT, VA_MID);
        txt(g, L"缩小到系统托盘继续运行，挂件保持不变；从托盘菜单「退出」才会真正退出。", g_fonts.tiny, p.muted, x + padX, yc + 139, innerW, 18, HA_LEFT, VA_MID);
        yc += h4 + 14;
    }

    /* ---------- 卡片 5：快捷录入 ---------- */
    {
        float h45 = 122;
        fill_round(g, x, yc, cardW, h45, 16, p.card);
        stroke_round(g, x, yc, cardW, h45, 16, p.border, 255, 1.f);
        txt(g, L"快捷录入", g_fonts.bodyB, p.text, x + padX, yc + 16, 200, 22, HA_LEFT, VA_MID);
        txt(g, L"在任何程序里按下全局快捷键，屏幕上方会弹出输入框；输入内容后按回车，直接加到「今天」的待办。", g_fonts.tiny, p.muted, x + padX, yc + 40, innerW, 16, HA_LEFT, VA_MID);
        float ky = yc + 72;
        txt(g, L"全局快捷键", g_fonts.body, p.text, x + padX, ky, 110, 30, HA_LEFT, VA_MID);
        wstring ks = g_hkRegistered ? hotkey_text() : L"未启用（被其他程序占用）";
        float kw = std::max(148.f, text_w(g, ks, g_fonts.bodyB) + 36);
        float kx = x + padX + 116;
        fill_round(g, kx, ky + 1, kw, 30, 8, p.bg);
        stroke_round(g, kx, ky + 1, kw, 30, 8, g_hkRegistered ? p.border : p.danger, 255, 1.f);
        txt(g, ks, g_fonts.bodyB, g_hkRegistered ? p.text : p.danger, kx, ky + 1, kw, 30, HA_CENTER, VA_MID);
        float hx = kx + kw + 12, hw = 122, hh = 30;
        bool hhov = is_hover(HK_SET_BTN, BTN_EDIT_HOTKEY);
        fill_round(g, hx, ky + 1, hw, hh, 9, hhov ? p.accentTint : p.bg);
        stroke_round(g, hx, ky + 1, hw, hh, 9, hhov ? p.accent : p.border, 255, 1.f);
        txt(g, L"修改快捷键…", g_fonts.small, hhov ? p.accentDeep : p.textSoft, hx, ky + 1, hw, hh, HA_CENTER, VA_MID);
        add_hot(hx, ky + 1, hw, hh, HK_SET_BTN, BTN_EDIT_HOTKEY);
        float hintW = x + cardW - padX - (hx + hw) - 12;
        if (hintW > 70) txt(g, L"默认 Ctrl + Alt + Space", g_fonts.tiny, p.muted, hx + hw + 12, ky + 1, hintW, hh, HA_LEFT, VA_MID);
        yc += h45 + 14;
    }

    /* ---------- 卡片 6：数据 ---------- */
    {
        float h5 = 162;
        fill_round(g, x, yc, cardW, h5, 16, p.card);
        stroke_round(g, x, yc, cardW, h5, 16, p.border, 255, 1.f);
        txt(g, L"数据", g_fonts.bodyB, p.text, x + padX, yc + 16, 200, 22, HA_LEFT, VA_MID);
        txt(g, g_customDataDir ? L"数据保存在你自定义的文件夹里（位置记在软件目录的 riji.cfg 中）；全程不联网、不上传。" : L"数据默认保存在软件目录的「数据」文件夹，可改到其他文件夹；全程不联网、不上传。",
            g_fonts.tiny, p.muted, x + padX, yc + 39, innerW, 16, HA_LEFT, VA_MID);
        fill_round(g, x + padX, yc + 62, innerW, 36, 9, p.bg);
        stroke_round(g, x + padX, yc + 62, innerW, 36, 9, p.border, 255, 1.f);
        txt(g, g_dbPath, g_fonts.small, p.textSoft, x + padX + 12, yc + 62, innerW - 24, 36, HA_LEFT, VA_MID);
        float bx = x + padX, by = yc + 110, bh = 32;
        auto data_btn = [&](float bxx, float bww, const wchar_t* label, int id) {
            bool hv = is_hover(HK_SET_BTN, id);
            fill_round(g, bxx, by, bww, bh, 9, hv ? p.accentTint : p.bg);
            stroke_round(g, bxx, by, bww, bh, 9, hv ? p.accent : p.border, 255, 1.f);
            txt(g, label, g_fonts.small, hv ? p.accentDeep : p.textSoft, bxx, by, bww, bh, HA_CENTER, VA_MID);
            add_hot(bxx, by, bww, bh, HK_SET_BTN, id);
        };
        data_btn(bx, 132, L"打开数据文件夹", BTN_OPEN_DATA); bx += 132 + 8;
        data_btn(bx, 104, L"更改位置…", BTN_CHANGE_DATA); bx += 104 + 8;
        if (g_customDataDir) data_btn(bx, 118, L"恢复默认位置", BTN_RESET_DATA);
        wstring cnt = L"共 " + tw((long long)g_todos.size()) + L" 条待办 · " + tw((long long)g_memos.size()) + L" 条备忘录";
        txt(g, cnt, g_fonts.tiny, p.muted, x + cardW - padX - 200, by, 200, bh, HA_RIGHT, VA_MID);
        yc += h5 + 14;
    }

    /* ---------- 卡片 7：关于 ---------- */
    {
        float h6 = 100;
        fill_round(g, x, yc, cardW, h6, 16, p.card);
        stroke_round(g, x, yc, cardW, h6, 16, p.border, 255, 1.f);
        txt(g, L"关于", g_fonts.bodyB, p.text, x + padX, yc + 16, 200, 22, HA_LEFT, VA_MID);
        txt(g, L"日迹 v1.3.1 · 本地运行、不联网、无后台服务 · 单文件绿色版", g_fonts.small, p.textSoft, x + padX, yc + 42, innerW, 20, HA_LEFT, VA_MID);
        txt(g, L"主题、挂件透明度与壁纸取色都在本机完成；数据只写进本机的 SQLite 文件。", g_fonts.tiny, p.muted, x + padX, yc + 66, innerW, 18, HA_LEFT, VA_MID);
        yc += h6;
    }
    g.Restore(st);
    float contentEnd = yc + g_scroll[PAGE_SETTINGS];
    float maxS = std::max(0.f, contentEnd + 18 - (H - 8));
    g_scrollMax[PAGE_SETTINGS] = maxS;
    if (g_scroll[PAGE_SETTINGS] > maxS) { g_scroll[PAGE_SETTINGS] = maxS; InvalidateRect(g_main, nullptr, FALSE); }
}

/* ======================= 主绘制 ======================= */
static void paint_toast(Graphics& g, float W, float H) {
    if (g_toast.empty()) return;
    float cw = W - 192;
    float twd = text_w(g, g_toast, g_fonts.smallB) - 4;
    float w = std::min(cw - 40, twd + 44);
    float x = 192 + (cw - w) / 2, y = H - 66;
    fill_round(g, x, y, w, 38, 12, g_effectiveDark ? 0x3A404C : 0x35302A, 242);
    txt(g, g_toast, g_fonts.smallB, g_effectiveDark ? 0xF2F0EA : 0xFCFAF6, x + 14, y, w - 28, 38, HA_CENTER, VA_MID);
}

static void main_paint(HDC dc) {
    RECT rc; GetClientRect(g_main, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    ensure_canvas(w, h);
    if (!g_canvasDc) return;
    float W = w / S(), H = h / S();
    g_hots.clear();
    g_inHotPaint = true;
    {
        Bitmap bmp(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)g_canvasBits);
        Graphics g(&bmp);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.ScaleTransform(S(), S());
        g.Clear(GC(g_pal.bg));
        paint_sidebar(g, W, H);
        switch (g_page) {
        case PAGE_TODAY: paint_today(g, W, H); break;
        case PAGE_CALENDAR: paint_calendar(g, W, H); break;
        case PAGE_MEMOS: paint_memos(g, W, H); break;
        case PAGE_SETTINGS: paint_settings(g, W, H); break;
        }
        paint_toast(g, W, H);
    }
    g_inHotPaint = false;
    BitBlt(dc, 0, 0, w, h, g_canvasDc, 0, 0, SRCCOPY);
}

void refresh_main() {
    if (!g_main) return;
    InvalidateRect(g_main, nullptr, FALSE);
    if (g_editAdd) InvalidateRect(g_editAdd, nullptr, TRUE);
    if (g_editMemo) InvalidateRect(g_editMemo, nullptr, TRUE);
}
void on_data_changed() {
    refresh_main();
    widget_refresh();
}

/* ======================= 日期选择弹层 ======================= */
static HWND g_popup = nullptr;
static int g_dpMode = 0; static long long g_dpTodoId = 0;
static int g_dpY = 2026, g_dpM = 1;
static HFONT g_dpFont = nullptr;
static Graphics* g_dpG = nullptr; // 绘制期间临时
static float g_dpMx = -1000, g_dpMy = -1000;
static RF g_dpPrev = {}, g_dpNext = {}, g_dpToday = {}, g_dpCells[42];
static int g_dpZ[42];
static const int DPW = 284, DPH = 318;
static int g_dpTargetZ = 0; // 当前选中目标日期
static bool g_dpRenderBusy = false;

static void popup_close() {
    if (g_popup) { ShowWindow(g_popup, SW_HIDE); if (GetCapture() == g_popup) ReleaseCapture(); }
    g_dpMode = 0;
    g_hoverKey.clear();
    InvalidateRect(g_main, nullptr, FALSE);
}

static void render_date_popup() {
    if (!g_popup || !g_main) return;
    float s = S();
    int w = (int)lround(DPW * s), h = (int)lround(DPH * s);
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = w; bi.bmiHeader.biHeight = -h; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ old = SelectObject(mem, bmp);
    memset(bits, 0, (size_t)w * h * 4);
    const Palette& p = g_pal;
    // 当前悬停/选中目标
    int hoverCell = -1;
    for (int i = 0; i < 42; i++) if (rf_has(g_dpCells[i], g_dpMx, g_dpMy)) hoverCell = i;
    {
        Bitmap bmp2(w, h, w * 4, PixelFormat32bppPARGB, (BYTE*)bits);
        Graphics g(&bmp2);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.ScaleTransform(s, s);
        // 阴影 + 卡片
        fill_round(g, 4, 6, DPW - 8, DPH - 14, 16, 0x000000, 26);
        fill_round(g, 2, 2, DPW - 8, DPH - 14, 14, p.card, 255);
        stroke_round(g, 2, 2, DPW - 8, DPH - 14, 14, p.border, 255, 1.f);
        float cardR = DPW - 6;
        // 头部
        g_dpPrev = { 8, 8, 38, 38 };
        g_dpNext = { cardR - 38, 8, cardR - 8, 38 };
        auto headBtn = [&](const RF& r, int dir, bool hov) {
            if (hov) fill_round(g, r.l, r.t, r.r - r.l, r.b - r.t, 9, p.lineSoft);
            draw_chevron(g, (r.l + r.r) / 2, (r.t + r.b) / 2, 11, dir, hov ? p.accentDeep : p.textSoft, 1.8f);
        };
        headBtn(g_dpPrev, 0, rf_has(g_dpPrev, g_dpMx, g_dpMy));
        headBtn(g_dpNext, 1, rf_has(g_dpNext, g_dpMx, g_dpMy));
        txt(g, tw(g_dpY) + L"年" + tw(g_dpM) + L"月", g_fonts.bodyB, p.text, 40, 8, cardR - 80, 30, HA_CENTER, VA_MID);
        // 星期
        const wchar_t* wd[7] = { L"一", L"二", L"三", L"四", L"五", L"六", L"日" };
        float x0 = 10, colW = (cardR - 20) / 7, gridTop = 68, cellH = 33;
        for (int i = 0; i < 7; i++) txt(g, wd[i], g_fonts.tiny, p.muted, x0 + i * colW, 43, colW, 20, HA_CENTER, VA_MID);
        int firstZ = days_from_civil(g_dpY, g_dpM, 1);
        int firstW = ((firstZ + 3) % 7 + 7) % 7;
        int todayZ = today_days();
        for (int i = 0; i < 42; i++) {
            int z = firstZ - firstW + i;
            int r = i / 7, c = i % 7;
            float cx0 = x0 + c * colW, cy0 = gridTop + r * cellH;
            g_dpCells[i] = { cx0, cy0, cx0 + colW, cy0 + cellH };
            g_dpZ[i] = z;
            int yy, mm, dd; civil_from_days(z, yy, mm, dd);
            bool outside = (yy != g_dpY || mm != g_dpM);
            bool sel = (z == g_dpTargetZ);
            bool isToday = (z == todayZ);
            bool hov = (i == hoverCell);
            float ccx = cx0 + colW / 2, ccy = cy0 + cellH / 2;
            if (sel) fill_round(g, ccx - 15, ccy - 14, 30, 28, 9, p.accentTint);
            else if (hov) fill_round(g, ccx - 15, ccy - 14, 30, 28, 9, p.lineSoft);
            if (isToday) {
                fill_round(g, ccx - 12, ccy - 12, 24, 24, 12, p.accent);
                txt(g, tw(dd), g_fonts.calB, p.onAccent, ccx - 16, ccy - 13, 32, 26, HA_CENTER, VA_MID);
            } else {
                unsigned col = sel ? p.accentDeep : (outside ? p.faint : p.text);
                txt(g, tw(dd), sel ? g_fonts.calB : g_fonts.cal, col, ccx - 16, ccy - 13, 32, 26, HA_CENTER, VA_MID, outside ? 150 : 255);
            }
            if (sel) stroke_round(g, ccx - 15, ccy - 14, 30, 28, 9, p.accent, 170, 1.4f);
        }
        g_dpToday = { 80, DPH - 46, cardR - 80, DPH - 20 };
        bool th = rf_has(g_dpToday, g_dpMx, g_dpMy);
        txt(g, L"设为今天", g_fonts.small, th ? p.accentDeep : p.muted, g_dpToday.l, g_dpToday.t, g_dpToday.r - g_dpToday.l, g_dpToday.b - g_dpToday.t, HA_CENTER, VA_MID);
    }
    POINT src = { 0, 0 }, dst = { 0, 0 };
    RECT wr; GetWindowRect(g_popup, &wr); dst.x = wr.left; dst.y = wr.top;
    SIZE sz = { w, h };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(g_popup, screen, &dst, &sz, mem, &src, 0, &blend, ULW_ALPHA);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

static void popup_take_date(int z) {
    wstring ds = date_from_days(z);
    int mode = g_dpMode; long long tid = g_dpTodoId;
    popup_close();
    if (mode == 1) {
        g_addDate = ds;
        wstring rel = rel_day(ds);
        show_toast(L"新待办将安排在 " + md_text(ds) + (rel.empty() ? L"" : L"（" + rel + L"）"));
        layout_edits();
        InvalidateRect(g_main, nullptr, FALSE);
        if (g_editAdd && IsWindowVisible(g_editAdd)) SetFocus(g_editAdd);
    } else if (mode == 2) {
        Todo* t = find_todo(tid);
        wstring shortName = t ? short_text(t->text, 10) : L"待办";
        db_update_todo_due(tid, ds);
        on_data_changed();
        show_toast(L"已把「" + shortName + L"」改到 " + md_text(ds) + L"（" + weekday_short(ds) + L"）");
    }
}

static void ensure_popup() {
    if (!g_popup) {
        g_popup = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, L"RijiDatePopupClass", L"", WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, g_inst, nullptr);
    }
}

static void show_date_popup(int mode, long long todoId, POINT anchorPx) {
    ensure_popup();
    if (!g_popup) return;
    g_dpMode = mode; g_dpTodoId = todoId;
    wstring cur = g_today;
    if (mode == 1 && !g_addDate.empty()) cur = g_addDate;
    if (mode == 2) { Todo* t = find_todo(todoId); if (t) cur = t->due; }
    int z = days_of_date(cur);
    g_dpTargetZ = z;
    int y, m, d; civil_from_days(z, y, m, d);
    g_dpY = y; g_dpM = m;
    int cy, cm, cd; civil_from_days(today_days(), cy, cm, cd);
    (void)cy; (void)cm; (void)cd;
    g_dpMx = g_dpMy = -1000;
    // 重新居中到今天/目标月份
    if (mode == 1) { int ty, tm, td; civil_from_days(today_days(), ty, tm, td); (void)ty; (void)tm; (void)td; }
    float s = S();
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int w = (int)lround(DPW * s), h = (int)lround(DPH * s);
    int px = anchorPx.x, py = anchorPx.y + 6;
    if (px + w > wa.right - 8) px = wa.right - 8 - w;
    if (px < wa.left + 8) px = wa.left + 8;
    if (py + h > wa.bottom - 8) py = anchorPx.y - h - 12;
    if (py < wa.top + 8) py = wa.top + 8;
    SetWindowPos(g_popup, HWND_TOPMOST, px, py, w, h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    render_date_popup();
    SetCapture(g_popup);
    SetFocus(g_popup);
    g_hoverKey.clear();
}

LRESULT CALLBACK DatePopupProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; BeginPaint(h, &ps); EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
        float oldx = g_dpMx, oldy = g_dpMy;
        g_dpMx = mx; g_dpMy = my;
        // 只在悬停区域变化时重绘
        auto regionOf = [&](float x, float y) -> int {
            if (rf_has(g_dpPrev, x, y)) return 1; if (rf_has(g_dpNext, x, y)) return 2; if (rf_has(g_dpToday, x, y)) return 3;
            for (int i = 0; i < 42; i++) if (rf_has(g_dpCells[i], x, y)) return 10 + i; return 0;
        };
        if (regionOf(oldx, oldy) != regionOf(mx, my)) { render_date_popup(); SetCursor(LoadCursorW(nullptr, regionOf(mx, my) ? IDC_HAND : IDC_ARROW)); }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
        if (rf_has(g_dpPrev, mx, my)) { g_dpM--; if (g_dpM < 1) { g_dpM = 12; g_dpY--; } render_date_popup(); return 0; }
        if (rf_has(g_dpNext, mx, my)) { g_dpM++; if (g_dpM > 12) { g_dpM = 1; g_dpY++; } render_date_popup(); return 0; }
        if (rf_has(g_dpToday, mx, my)) { popup_take_date(today_days()); return 0; }
        for (int i = 0; i < 42; i++) if (rf_has(g_dpCells[i], mx, my)) { popup_take_date(g_dpZ[i]); return 0; }
        popup_close();
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) { popup_close(); return 0; }
        return 0;
    case WM_CAPTURECHANGED:
        // 失去捕获（例如点了别的窗口）时收起
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

/* ======================= 输入对话框（编辑文字/备忘录） ======================= */
static HWND g_dlg = nullptr, g_dlgEdit = nullptr;
static WNDPROC g_dlgEditOld = nullptr;
static HFONT g_dlgFont = nullptr;
static bool g_dlgMultiline = false, g_dlgDone = false, g_dlgOk = false, g_dlgQuick = false;
static wstring g_dlgText;
static float g_dlgW = 470, g_dlgH = 206;
static RF g_dlgEditCard = {}, g_dlgEditRc = {}, g_dlgOkRc = {}, g_dlgCancelRc = {};
static float g_dlgMx = -1000, g_dlgMy = -1000;

static LRESULT CALLBACK DlgEditProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_KEYDOWN) {
        if (wp == VK_RETURN) {
            if (!g_dlgMultiline || (GetKeyState(VK_CONTROL) & 0x8000)) { PostMessageW(g_dlg, WM_DLG_OK, 0, 0); return 0; }
        } else if (wp == VK_ESCAPE) { PostMessageW(g_dlg, WM_DLG_CANCEL, 0, 0); return 0; }
    }
    if (m == WM_CHAR) {
        if (!g_dlgMultiline && (wp == L'\r' || wp == L'\n' || wp == 27)) return 0;
        if (g_dlgMultiline && wp == L'\r' && (GetKeyState(VK_CONTROL) & 0x8000)) return 0;
    }
    return CallWindowProcW(g_dlgEditOld, h, m, wp, lp);
}

static void dlg_layout() {
    const float pad = 24;
    if (g_dlgMultiline) {
        g_dlgW = 520; g_dlgH = 304;
        g_dlgEditCard = { pad, 22, g_dlgW - pad, 22 + 196 };
        g_dlgEditRc = { pad + 12, 22 + 10, g_dlgW - pad - 12, 22 + 196 - 10 };
        g_dlgCancelRc = { g_dlgW - pad - 180, g_dlgH - 22 - 34, g_dlgW - pad - 104, g_dlgH - 22 };
        g_dlgOkRc = { g_dlgW - pad - 94, g_dlgH - 22 - 34, g_dlgW - pad, g_dlgH - 22 };
    } else {
        g_dlgW = 470; g_dlgH = 204;
        g_dlgEditCard = { pad, 24, g_dlgW - pad, 24 + 50 };
        g_dlgEditRc = { pad + 12, 24 + 9, g_dlgW - pad - 12, 24 + 50 - 9 };
        g_dlgCancelRc = { g_dlgW - pad - 172, g_dlgH - 24 - 34, g_dlgW - pad - 104, g_dlgH - 24 };
        g_dlgOkRc = { g_dlgW - pad - 94, g_dlgH - 24 - 34, g_dlgW - pad, g_dlgH - 24 };
    }
}

static void dlg_paint(HDC dc) {
    const Palette& p = g_pal;
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.ScaleTransform(S(), S());
    g.Clear(GC(p.bg));
    // 编辑框底卡
    fill_round(g, g_dlgEditCard.l, g_dlgEditCard.t, g_dlgEditCard.r - g_dlgEditCard.l, g_dlgEditCard.b - g_dlgEditCard.t, 12, p.card);
    stroke_round(g, g_dlgEditCard.l, g_dlgEditCard.t, g_dlgEditCard.r - g_dlgEditCard.l, g_dlgEditCard.b - g_dlgEditCard.t, 12, mixc(p.border, p.accent, 0.3f), 255, 1.2f);
    // 取消
    bool ch = rf_has(g_dlgCancelRc, g_dlgMx, g_dlgMy);
    fill_round(g, g_dlgCancelRc.l, g_dlgCancelRc.t, g_dlgCancelRc.r - g_dlgCancelRc.l, g_dlgCancelRc.b - g_dlgCancelRc.t, 10, ch ? p.lineSoft : p.card);
    stroke_round(g, g_dlgCancelRc.l, g_dlgCancelRc.t, g_dlgCancelRc.r - g_dlgCancelRc.l, g_dlgCancelRc.b - g_dlgCancelRc.t, 10, p.border, 255, 1.f);
    txt(g, L"取消", g_fonts.small, p.textSoft, g_dlgCancelRc.l, g_dlgCancelRc.t, g_dlgCancelRc.r - g_dlgCancelRc.l, g_dlgCancelRc.b - g_dlgCancelRc.t, HA_CENTER, VA_MID);
    // 确定
    bool oh = rf_has(g_dlgOkRc, g_dlgMx, g_dlgMy);
    fill_round(g, g_dlgOkRc.l, g_dlgOkRc.t, g_dlgOkRc.r - g_dlgOkRc.l, g_dlgOkRc.b - g_dlgOkRc.t, 10, oh ? p.accentDeep : p.accent);
    txt(g, L"确定", g_fonts.smallB, p.onAccent, g_dlgOkRc.l, g_dlgOkRc.t, g_dlgOkRc.r - g_dlgOkRc.l, g_dlgOkRc.b - g_dlgOkRc.t, HA_CENTER, VA_MID);
    txt(g, g_dlgMultiline ? L"Ctrl + 回车 保存 · Esc 取消" : (g_dlgQuick ? L"回车 添加到今天 · Esc 取消" : L"回车 保存 · Esc 取消"), g_fonts.tiny, p.muted, g_dlgCancelRc.l - 200, g_dlgCancelRc.t, 190, g_dlgCancelRc.b - g_dlgCancelRc.t, HA_LEFT, VA_MID);
}

static void dlg_commit() {
    if (!g_dlg || g_dlgDone) return;
    int len = GetWindowTextLengthW(g_dlgEdit);
    wstring s((size_t)len + 1, L'\0');
    GetWindowTextW(g_dlgEdit, &s[0], len + 1);
    s.resize((size_t)len);
    s = trim_ws(s);
    if (s.empty()) { MessageBeep(MB_OK); return; }
    g_dlgText = s; g_dlgOk = true; g_dlgDone = true;
    DestroyWindow(g_dlg);
}
static void dlg_cancel() {
    if (!g_dlg || g_dlgDone) return;
    g_dlgOk = false; g_dlgDone = true;
    DestroyWindow(g_dlg);
}

LRESULT CALLBACK DialogProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: {
        dlg_layout();
        g_dlgFont = CreateFontW(-(LONG)lround(15.2f * S()), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        DWORD st = WS_CHILD | WS_VISIBLE | (g_dlgMultiline ? (ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN) : ES_AUTOHSCROLL);
        g_dlgEdit = CreateWindowExW(0, L"EDIT", g_dlgText.c_str(), st, 0, 0, 10, 10, h, (HMENU)(INT_PTR)100, g_inst, nullptr);
        g_dlgEditOld = (WNDPROC)SetWindowLongPtrW(g_dlgEdit, GWLP_WNDPROC, (LONG_PTR)DlgEditProc);
        SendMessageW(g_dlgEdit, WM_SETFONT, (WPARAM)g_dlgFont, TRUE);
        SendMessageW(g_dlgEdit, EM_SETLIMITTEXT, 2000, 0);
        SetWindowPos(g_dlgEdit, nullptr, (int)lround(g_dlgEditRc.l * S()), (int)lround(g_dlgEditRc.t * S()), (int)lround((g_dlgEditRc.r - g_dlgEditRc.l) * S()), (int)lround((g_dlgEditRc.b - g_dlgEditRc.t) * S()), SWP_NOZORDER);
        SendMessageW(g_dlgEdit, EM_SETSEL, 0, -1);
        SetFocus(g_dlgEdit);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        dlg_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        SetTextColor(dc, RGB((g_pal.text >> 16) & 255, (g_pal.text >> 8) & 255, g_pal.text & 255));
        SetBkColor(dc, RGB((g_pal.card >> 16) & 255, (g_pal.card >> 8) & 255, g_pal.card & 255));
        return (LRESULT)g_brCard;
    }
    case WM_MOUSEMOVE: {
        float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
        bool ch = rf_has(g_dlgCancelRc, g_dlgMx, g_dlgMy), oh = rf_has(g_dlgOkRc, g_dlgMx, g_dlgMy);
        g_dlgMx = mx; g_dlgMy = my;
        if (ch != rf_has(g_dlgCancelRc, mx, my) || oh != rf_has(g_dlgOkRc, mx, my)) InvalidateRect(h, nullptr, FALSE);
        SetCursor(LoadCursorW(nullptr, (rf_has(g_dlgCancelRc, mx, my) || rf_has(g_dlgOkRc, mx, my)) ? IDC_HAND : IDC_ARROW));
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
        if (rf_has(g_dlgOkRc, mx, my)) { dlg_commit(); return 0; }
        if (rf_has(g_dlgCancelRc, mx, my)) { dlg_cancel(); return 0; }
        return 0;
    }
    case WM_DLG_OK: dlg_commit(); return 0;
    case WM_DLG_CANCEL: dlg_cancel(); return 0;
    case WM_CLOSE:
        if (g_dlg == h) dlg_cancel();
        else DestroyWindow(h);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static bool dlg_input(HWND parent, const wstring& title, wstring& text, bool multiline, bool quick = false) {
    if (g_dlg) return false; // 防止嵌套弹窗
    g_dlgMultiline = multiline; g_dlgQuick = quick; g_dlgDone = false; g_dlgOk = false; g_dlgText = text; g_dlgMx = g_dlgMy = -1000;
    dlg_layout();
    float s = S();
    int cw = (int)lround(g_dlgW * s), ch = (int)lround(g_dlgH * s);
    RECT wr = { 0, 0, cw, ch };
    AdjustWindowRectExForDpi(&wr, WS_POPUP | WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME, GetDpiForWindow(parent));
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int x = 0, y = 0;
    if (quick) {
        // 全局快捷录入：贴着屏幕上方居中弹出，不依赖主窗口是否可见
        RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        x = wa.left + ((wa.right - wa.left) - ww) / 2;
        y = wa.top + (int)lround(110 * s);
    } else {
        RECT pr; GetWindowRect(parent, &pr);
        x = pr.left + ((pr.right - pr.left) - ww) / 2; y = pr.top + ((pr.bottom - pr.top) - wh) / 2;
    }
    DWORD exStyle = WS_EX_DLGMODALFRAME | WS_CLIPCHILDREN | (quick ? (WS_EX_TOPMOST | WS_EX_TOOLWINDOW) : 0);
    g_dlg = CreateWindowExW(exStyle, L"RijiDialogClass", title.c_str(), WS_POPUP | WS_CAPTION | WS_SYSMENU,
        x, y, ww, wh, parent, nullptr, g_inst, nullptr);
    if (!g_dlg) return false;
    apply_dwm_theme(g_dlg);
    EnableWindow(parent, FALSE);
    ShowWindow(g_dlg, SW_SHOW);
    SetForegroundWindow(g_dlg);
    MSG msg;
    while (!g_dlgDone) {
        BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); break; }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_dlg = nullptr; g_dlgEdit = nullptr;
    if (g_dlgFont) { DeleteObject(g_dlgFont); g_dlgFont = nullptr; }
    EnableWindow(parent, TRUE);
    if (!quick || IsWindowVisible(parent)) SetForegroundWindow(parent);
    if (g_dlgOk) { text = g_dlgText; return true; }
    return false;
}

/* ======================= 全局快捷录入 ======================= */
static wstring vk_name(int vk) {
    if (vk >= 'A' && vk <= 'Z') return wstring(1, (wchar_t)vk);
    if (vk >= '0' && vk <= '9') return wstring(1, (wchar_t)vk);
    if (vk >= VK_F1 && vk <= VK_F24) return L"F" + std::to_wstring(vk - VK_F1 + 1);
    switch (vk) {
    case VK_SPACE: return L"Space"; case VK_TAB: return L"Tab"; case VK_RETURN: return L"Enter";
    case VK_BACK: return L"Backspace"; case VK_INSERT: return L"Insert"; case VK_DELETE: return L"Delete";
    case VK_HOME: return L"Home"; case VK_END: return L"End"; case VK_PRIOR: return L"PageUp"; case VK_NEXT: return L"PageDown";
    case VK_UP: return L"↑"; case VK_DOWN: return L"↓"; case VK_LEFT: return L"←"; case VK_RIGHT: return L"→";
    case VK_OEM_1: return L";"; case VK_OEM_PLUS: return L"="; case VK_OEM_COMMA: return L","; case VK_OEM_MINUS: return L"-";
    case VK_OEM_PERIOD: return L"."; case VK_OEM_2: return L"/"; case VK_OEM_3: return L"`"; case VK_OEM_4: return L"[";
    case VK_OEM_5: return L"\\"; case VK_OEM_6: return L"]"; case VK_OEM_7: return L"'";
    }
    wchar_t b[32] = {}; swprintf(b, 32, L"VK_%02X", vk & 0xFF); return b;
}
static wstring hotkey_string(int mod, int vk) {
    wstring s;
    if (mod & 2) s += L"Ctrl + ";
    if (mod & 1) s += L"Alt + ";
    if (mod & 4) s += L"Shift + ";
    if (mod & 8) s += L"Win + ";
    if (vk > 0) s += vk_name(vk);
    else if (s.size() >= 3) s.resize(s.size() - 3);
    return s;
}
wstring hotkey_text() { return hotkey_string(g_hkMod, g_hkVk); }
bool hotkey_is_registered() { return g_hkRegistered; }

static UINT hk_mod_fs(int mod) {
    UINT fs = MOD_NOREPEAT;
    if (mod & 1) fs |= MOD_ALT;
    if (mod & 2) fs |= MOD_CONTROL;
    if (mod & 4) fs |= MOD_SHIFT;
    if (mod & 8) fs |= MOD_WIN;
    return fs;
}
static bool hk_try_register(int mod, int vk) {
    if (!g_main) return false;
    if (g_hkRegistered) { UnregisterHotKey(g_main, HOTKEY_QUICK_ID); g_hkRegistered = false; }
    if (vk <= 0 || mod == 0) return false;
    if (RegisterHotKey(g_main, HOTKEY_QUICK_ID, hk_mod_fs(mod), (UINT)vk)) { g_hkRegistered = true; return true; }
    return false;
}
void hotkey_init() {
    g_hkMod = g_set.quickMod; g_hkVk = g_set.quickVk;
    if (g_hkMod == 0 || g_hkVk <= 0) { g_hkMod = 3; g_hkVk = VK_SPACE; }
    if (!hk_try_register(g_hkMod, g_hkVk)) g_hkRegistered = false;
}

static HWND g_hkWin = nullptr;
static bool g_hkDone = false, g_hkOk = false;
static int g_hkOutMod = 0, g_hkOutVk = 0;
static wstring g_hkPreview;

static void hk_capture_paint(HDC dc, float W, float H) {
    Graphics g(dc);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.ScaleTransform(S(), S());
    const Palette& p = g_pal;
    g.Clear(GC(p.bg));
    fill_rect(g, 0, 0, 1, H, p.border); fill_rect(g, W - 1, 0, 1, H, p.border);
    fill_rect(g, 0, 0, W, 1, p.border); fill_rect(g, 0, H - 1, W, 1, p.border);
    txt(g, L"设置快捷录入快捷键", g_fonts.bodyB, p.text, 24, 16, W - 48, 26, HA_LEFT, VA_MID);
    wstring desc = L"请直接按下新的组合键：需包含 Ctrl / Alt / Shift / Win 中至少一个，再加一个普通键。";
    float dh = std::max(18.f, text_h(g, desc, g_fonts.tiny, W - 48, true));
    txt(g, desc, g_fonts.tiny, p.muted, 24, 46, W - 48, dh, HA_LEFT, VA_TOP, 255, true);
    float boxY = 98, boxH = 44;
    fill_round(g, 24, boxY, W - 48, boxH, 12, p.card);
    stroke_round(g, 24, boxY, W - 48, boxH, 12, p.border, 255, 1.f);
    wstring pv = g_hkPreview.empty() ? L"等待按键…" : g_hkPreview;
    txt(g, pv, g_fonts.bodyB, g_hkPreview.empty() ? p.muted : p.accentDeep, 24, boxY, W - 48, boxH, HA_CENTER, VA_MID);
    txt(g, L"Esc 取消 · 设置后立即生效", g_fonts.tiny, p.muted, 24, 154, W - 48, 18, HA_CENTER, VA_MID);
}

LRESULT CALLBACK HotkeyProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT rc; GetClientRect(h, &rc);
        if (dc) hk_capture_paint(dc, rc.right / S(), rc.bottom / S());
        EndPaint(h, &ps);
        return 0;
    }
    case WM_SYSKEYDOWN:
    case WM_KEYDOWN: {
        UINT vk = (UINT)wp;
        if (vk == VK_ESCAPE) { g_hkOk = false; g_hkDone = true; DestroyWindow(h); return 0; }
        bool isMod = (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL || vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
                      vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT || vk == VK_LWIN || vk == VK_RWIN);
        int mod = 0;
        if (GetKeyState(VK_CONTROL) & 0x8000) mod |= 2;
        if (GetKeyState(VK_MENU) & 0x8000) mod |= 1;
        if (GetKeyState(VK_SHIFT) & 0x8000) mod |= 4;
        if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) mod |= 8;
        if (m == WM_SYSKEYDOWN && (lp & (1 << 29))) mod |= 1;
        if (isMod) {
            // 只按了修饰键：实时预览，但不结束
            wstring s = hotkey_string(mod, 0);
            g_hkPreview = s.empty() ? L"等待按键…" : s + L" + …";
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        if (mod == 0) {
            g_hkPreview = L"需要至少一个修饰键（Ctrl / Alt / Shift / Win）";
            MessageBeep(MB_OK);
            InvalidateRect(h, nullptr, FALSE);
            return 0;
        }
        g_hkOutMod = mod; g_hkOutVk = (int)vk; g_hkOk = true; g_hkDone = true;
        DestroyWindow(h);
        return 0;
    }
    case WM_CLOSE: g_hkOk = false; g_hkDone = true; DestroyWindow(h); return 0;
    case WM_DESTROY: if (g_hkWin == h) g_hkWin = nullptr; return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

static bool hotkey_capture_dialog(int& mod, int& vk) {
    if (g_hkWin) return false;
    g_hkDone = false; g_hkOk = false; g_hkOutMod = 0; g_hkOutVk = 0; g_hkPreview.clear();
    const float W = 460, H = 186;
    float s = S();
    int cw = (int)lround(W * s), ch = (int)lround(H * s);
    RECT pr; GetWindowRect(g_main, &pr);
    int x = pr.left + ((pr.right - pr.left) - cw) / 2, y = pr.top + ((pr.bottom - pr.top) - ch) / 2;
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    if (x < wa.left) x = wa.left;
    if (y < wa.top) y = wa.top;
    g_hkWin = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"RijiHotkeyClass", L"设置快捷键", WS_POPUP,
        x, y, cw, ch, g_main, nullptr, g_inst, nullptr);
    if (!g_hkWin) return false;
    EnableWindow(g_main, FALSE);
    ShowWindow(g_hkWin, SW_SHOW);
    SetForegroundWindow(g_hkWin);
    SetFocus(g_hkWin);
    MSG msg;
    while (!g_hkDone) {
        BOOL r = GetMessageW(&msg, nullptr, 0, 0);
        if (r <= 0) { if (r == 0) PostQuitMessage((int)msg.wParam); break; }
        DispatchMessageW(&msg);
    }
    if (g_hkWin) { DestroyWindow(g_hkWin); g_hkWin = nullptr; }
    EnableWindow(g_main, TRUE);
    SetForegroundWindow(g_main);
    if (g_hkOk) { mod = g_hkOutMod; vk = g_hkOutVk; return true; }
    return false;
}

void refresh_today_if_needed();
static void quick_capture_start() {
    if (!g_main || g_dlg || g_hkWin) return;
    refresh_today_if_needed();
    wstring text;
    if (dlg_input(g_main, L"快捷录入 · 回车添加到今天", text, false, true)) {
        text = trim_ws(text);
        if (!text.empty()) {
            db_add_todo(text, g_today);
            if (IsWindowVisible(g_main) && g_page == PAGE_TODAY) g_scroll[PAGE_TODAY] = 0;
            on_data_changed();
            layout_edits();
            if (IsWindowVisible(g_main)) show_toast(L"已添加到今天的待办：" + short_text(text, 16));
        }
    }
}

/* ======================= 系统颜色选择 ======================= */
static void choose_custom_color() {
    static COLORREF cust[16] = {};
    CHOOSECOLORW cc = { sizeof(cc) };
    cc.hwndOwner = g_main;
    cc.lpCustColors = cust;
    cc.rgbResult = RGB((g_pal.accent >> 16) & 255, (g_pal.accent >> 8) & 255, g_pal.accent & 255);
    cc.Flags = CC_FULLOPEN | CC_RGBINIT | CC_ANYCOLOR;
    if (ChooseColorW(&cc)) {
        unsigned c = ((unsigned)GetRValue(cc.rgbResult) << 16) | ((unsigned)GetGValue(cc.rgbResult) << 8) | GetBValue(cc.rgbResult);
        g_set.accent = hex_from_rgb(c);
        save_setting(L"accent", g_set.accent);
        apply_theme();
        show_toast(L"已应用自定义主色 " + g_set.accent);
    }
}

/* ======================= 待办 / 备忘录操作 ======================= */
static void do_add_todo() {
    if (!g_editAdd) return;
    int len = GetWindowTextLengthW(g_editAdd);
    wstring s((size_t)len + 1, L'\0');
    GetWindowTextW(g_editAdd, &s[0], len + 1);
    s.resize((size_t)len);
    s = trim_ws(s);
    if (s.empty()) { SetFocus(g_editAdd); return; }
    wstring due = g_addDate.empty() ? g_today : g_addDate;
    db_add_todo(s, due);
    SetWindowTextW(g_editAdd, L"");
    bool moved = due != g_today;
    g_addDate = g_today;
    g_scroll[PAGE_TODAY] = 0;
    on_data_changed();
    if (moved) show_toast(L"已添加到 " + md_text(due) + L"（" + weekday_short(due) + L"）");
    layout_edits();
    SetFocus(g_editAdd);
}
static void do_cancel_memo() {
    g_memoComposerOpen = false;
    if (g_editMemo) SetWindowTextW(g_editMemo, L"");
    layout_edits();
    InvalidateRect(g_main, nullptr, FALSE);
}
static void do_save_memo() {
    if (!g_editMemo) return;
    int len = GetWindowTextLengthW(g_editMemo);
    wstring s((size_t)len + 1, L'\0');
    GetWindowTextW(g_editMemo, &s[0], len + 1);
    s.resize((size_t)len);
    s = trim_ws(s);
    if (s.empty()) { show_toast(L"写点内容再保存吧"); SetFocus(g_editMemo); return; }
    db_add_memo(s);
    SetWindowTextW(g_editMemo, L"");
    g_memoComposerOpen = false;
    g_scroll[PAGE_MEMOS] = 0;
    on_data_changed();
    layout_edits();
    show_toast(L"已保存到备忘录");
}

static void edit_todo_dialog(long long id) {
    Todo* t = find_todo(id);
    if (!t) return;
    wstring text = t->text;
    if (dlg_input(g_main, L"编辑待办", text, false)) {
        db_update_todo_text(id, text);
        on_data_changed();
    }
}
static void show_todo_menu(long long id) {
    Todo* t = find_todo(id);
    if (!t) return;
    vector<const Memo*> dummy; (void)dummy;
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, L"编辑文字");
    AppendMenuW(m, MF_STRING, 2, L"修改日期…");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 3, L"删除");
    POINT pt; GetCursorPos(&pt);
    SetForegroundWindow(g_main);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, g_main, nullptr);
    DestroyMenu(m);
    PostMessageW(g_main, WM_NULL, 0, 0);
    if (cmd == 1) edit_todo_dialog(id);
    else if (cmd == 2) show_date_popup(2, id, pt);
    else if (cmd == 3) {
        if (confirm_box(L"确定删除这条待办吗？\n删除后无法恢复。")) {
            db_delete_todo(id);
            on_data_changed();
            show_toast(L"已删除待办");
        }
    }
}
static void edit_memo_dialog(long long id) {
    Memo* m = find_memo(id);
    if (!m) return;
    wstring text = m->text;
    if (dlg_input(g_main, L"编辑备忘录", text, true)) {
        db_update_memo(id, text);
        on_data_changed();
        show_toast(L"已更新备忘录");
    }
}

static void switch_page(int page) {
    if (page < 0 || page > 3) return;
    if (g_page != page) {
        g_page = (Page)page;
        g_hoverKey.clear();
        InvalidateRect(g_main, nullptr, FALSE);
    }
    layout_edits();
}

static void toggle_setting(int id) {
    const Palette& p = g_pal; (void)p;
    switch (id) {
    case TG_WIDGET:
        g_set.showWidget = !g_set.showWidget;
        save_setting(L"show_widget", g_set.showWidget ? L"1" : L"0");
        widget_set_visible(g_set.showWidget);
        break;
    case TG_AUTOSTART:
        g_set.autostart = !g_set.autostart;
        save_setting(L"autostart", g_set.autostart ? L"1" : L"0");
        apply_autostart(g_set.autostart);
        show_toast(g_set.autostart ? L"已开启开机自动启动" : L"已关闭开机自动启动");
        break;
    case TG_WP_COEXIST:
        g_set.wpCoexist = !g_set.wpCoexist;
        save_setting(L"wp_coexist", g_set.wpCoexist ? L"1" : L"0");
        widget_apply_level();
        break;
    case TG_WP_CONTROL:
        g_set.wpControl = !g_set.wpControl;
        save_setting(L"wp_control", g_set.wpControl ? L"1" : L"0");
        break;
    case TG_WP_PICK:
        g_set.wpPick = !g_set.wpPick;
        save_setting(L"wp_pick", g_set.wpPick ? L"1" : L"0");
        if (g_set.wpPick) show_toast(L"已开启壁纸吸色：点下方按钮即可取色");
        break;
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

static void set_widget_level(int level) {
    g_set.widgetLevel = (level == 1) ? 1 : 0;
    save_setting(L"widget_level", g_set.widgetLevel == 1 ? L"1" : L"0");
    widget_apply_level();
    show_toast(g_set.widgetLevel == 0 ? L"挂件已切换为「始终置顶」" : L"挂件已切换为「贴到桌面」");
    InvalidateRect(g_main, nullptr, FALSE);
}

static void set_widget_rows(int rows) {
    rows = clamp_widget_rows(rows);
    if (rows == g_set.widgetRows) return;
    g_set.widgetRows = rows;
    save_setting(L"widget_rows", tw(g_set.widgetRows));
    widget_rows_changed();
    InvalidateRect(g_main, nullptr, FALSE);
}

static void apply_role_preset(const wstring& id) {
    if (id == L"ink") {
        if (g_set.mode != L"dark") { g_autoInkPrevMode = g_set.mode; g_set.mode = L"dark"; save_setting(L"mode", g_set.mode); }
        else g_autoInkPrevMode.clear();
    } else {
        if (!g_autoInkPrevMode.empty()) { g_set.mode = g_autoInkPrevMode; g_autoInkPrevMode.clear(); save_setting(L"mode", g_set.mode); }
    }
    g_set.theme = id;
    g_set.accent.clear();
    save_setting(L"theme", g_set.theme);
    save_setting(L"accent", L"");
    apply_theme();
}

static void pick_opacity_from_x(float mx) {
    float l = g_opacityTrack.l + 6, r = g_opacityTrack.r - 6; // 对应 trX..trX+trW
    float t = (mx - l) / std::max(1.f, r - l);
    if (t < 0) t = 0; if (t > 1) t = 1;
    int v = (int)lround(40 + t * 60);
    v = ((v + 1) / 2) * 2; // 以 2% 为步进，手感更细
    if (v < 40) v = 40; if (v > 100) v = 100;
    if (v == g_set.widgetOpacity) return;
    g_set.widgetOpacity = v;
    widget_opacity_changed();
    InvalidateRect(g_main, nullptr, FALSE);
}

static void handle_hot(const Hot& h) {
    switch (h.kind) {
    case HK_NAV: switch_page(h.aux); break;
    case HK_FIX_WIDGET:
        g_set.showWidget = !g_set.showWidget;
        save_setting(L"show_widget", g_set.showWidget ? L"1" : L"0");
        widget_set_visible(g_set.showWidget);
        show_toast(g_set.showWidget ? L"挂件已固定到桌面 · 可在设置里调整层级与透明度" : L"已收起桌面挂件");
        InvalidateRect(g_main, nullptr, FALSE);
        break;
    case HK_ADD_DATE: {
        POINT pt; ClientToScreen(g_main, &pt);
        pt.x += (LONG)lround(h.rc.l * S());
        pt.y += (LONG)lround(h.rc.b * S());
        show_date_popup(1, 0, pt);
        break;
    }
    case HK_ADD_BTN: do_add_todo(); break;
    case HK_TODO_CHECK: {
        Todo* t = find_todo(h.id);
        if (t) { db_set_todo_done(h.id, !t->done); on_data_changed(); }
        break;
    }
    case HK_TODO_MENU: show_todo_menu(h.id); break;
    case HK_CAL_PREV: nav_month(-1); break;
    case HK_CAL_NEXT: nav_month(1); break;
    case HK_CAL_TODAY: select_date(g_today, true); break;
    case HK_CAL_DAY: select_date(date_from_days((int)h.id), true); break;
    case HK_DETAIL_CHECK: {
        Todo* t = find_todo(h.id);
        if (t) { db_set_todo_done(h.id, !t->done); on_data_changed(); }
        break;
    }
    case HK_MEMO_ADD:
        g_memoComposerOpen = true;
        g_hoverKey.clear();
        InvalidateRect(g_main, nullptr, FALSE);
        layout_edits();
        if (g_editMemo) { SetWindowTextW(g_editMemo, L""); SetFocus(g_editMemo); }
        break;
    case HK_MEMO_CANCEL: do_cancel_memo(); break;
    case HK_MEMO_SAVE: do_save_memo(); break;
    case HK_MEMO_CARD:
    case HK_MEMO_EDIT: edit_memo_dialog(h.id); break;
    case HK_MEMO_PIN: {
        Memo* m = find_memo(h.id);
        if (m) { db_set_memo_pin(h.id, !m->pinned); on_data_changed(); show_toast(m->pinned ? L"已置顶" : L"已取消置顶"); }
        break;
    }
    case HK_MEMO_DEL: {
        if (confirm_box(L"确定删除这条备忘录吗？\n删除后无法恢复。")) {
            db_delete_memo(h.id);
            on_data_changed();
            show_toast(L"已删除备忘录");
        }
        break;
    }
    case HK_SET_PRESET: {
        const auto& presets = theme_presets();
        if (h.aux >= 0 && h.aux < (int)presets.size()) apply_role_preset(presets[h.aux].id);
        break;
    }
    case HK_SET_COLOR: choose_custom_color(); break;
    case HK_SET_COLOR_RESET:
        g_set.accent.clear(); save_setting(L"accent", L""); apply_theme(); show_toast(L"已恢复预设主色");
        break;
    case HK_SET_MODE: {
        const wchar_t* mvals[3] = { L"light", L"dark", L"system" };
        if (h.aux >= 0 && h.aux < 3) {
            g_autoInkPrevMode.clear();
            g_set.mode = mvals[h.aux];
            save_setting(L"mode", g_set.mode);
            apply_theme();
        }
        break;
    }
    case HK_SET_TOGGLE: toggle_setting((int)h.id); break;
    case HK_SET_LEVEL: set_widget_level(h.aux); break;
    case HK_SET_ROWS: set_widget_rows(g_set.widgetRows + (h.aux ? 1 : -1)); break;
    case HK_SET_WE_TEST: {
        const wchar_t* cmds[3] = { L"pause", L"play", L"nextWallpaper" };
        const wchar_t* okMsg[3] = { L"已发送：暂停动态壁纸", L"已发送：继续动态壁纸", L"已发送：下一张壁纸" };
        if (h.aux >= 0 && h.aux < 3) {
            if (start_wallpaper_control(cmds[h.aux])) show_toast(okMsg[h.aux]);
            else show_toast(L"未检测到 Wallpaper Engine，无法发送壁纸命令");
        }
        break;
    }
    case HK_SET_BTN:
        if (h.id == BTN_WP_PICK) {
            if (!g_set.wpPick) show_toast(L"请先打开上方「壁纸吸色」开关");
            else start_wallpaper_pick();
        } else if (h.id == BTN_OPEN_DATA) {
            ShellExecuteW(nullptr, L"open", g_dataDir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        } else if (h.id == BTN_CHANGE_DATA || h.id == BTN_RESET_DATA) {
            wstring dir = (h.id == BTN_RESET_DATA) ? g_defaultDataDir : g_dataDir;
            const wchar_t* title = (h.id == BTN_RESET_DATA) ? L"恢复默认数据位置（软件目录\\数据）" : L"更改数据存放位置（输入或粘贴文件夹路径）";
            if (dlg_input(g_main, title, dir, false)) {
                dir = trim_ws(dir);
                wstring err;
                if (data_change_dir(dir, err)) {
                    on_data_changed();
                    tray_update_tip();
                    show_toast(L"数据位置已更新：" + g_dbPath, 3600);
                } else {
                    show_toast(L"更改失败：" + err, 4200);
                }
            }
        } else if (h.id == BTN_EDIT_HOTKEY) {
            int newMod = 0, newVk = 0;
            if (hotkey_capture_dialog(newMod, newVk)) {
                int oldMod = g_hkMod, oldVk = g_hkVk;
                bool wasReg = g_hkRegistered;
                if (hk_try_register(newMod, newVk)) {
                    g_hkMod = newMod; g_hkVk = newVk;
                    g_set.quickMod = newMod; g_set.quickVk = newVk;
                    save_setting(L"hk_mod", tw((long long)newMod));
                    save_setting(L"hk_vk", tw((long long)newVk));
                    InvalidateRect(g_main, nullptr, FALSE);
                    show_toast(L"快捷录入已改为：" + hotkey_text());
                } else {
                    // 新快捷键被占用：回滚到旧快捷键
                    g_hkMod = oldMod; g_hkVk = oldVk;
                    if (wasReg) hk_try_register(oldMod, oldVk);
                    InvalidateRect(g_main, nullptr, FALSE);
                    show_toast(L"该组合已被其他程序占用（或无效），已保留原快捷键", 3600);
                }
            }
        }
        break;
    }
}

/* ======================= 创建 / 显示 / 隐藏 / 退出 ======================= */
static void init_dates() {
    g_today = today_string();
    g_addDate = g_today;
    g_selDate = g_today;
    int y, m, d; civil_from_days(today_days(), y, m, d);
    g_calY = y; g_calM = m;
    g_scroll[0] = g_scroll[1] = g_scroll[2] = g_scroll[3] = 0;
}
void refresh_today_if_needed() {
    wstring t = today_string();
    if (t != g_today) {
        wstring old = g_today;
        g_today = t;
        if (g_addDate == old) g_addDate = g_today;
        if (g_selDate == old) g_selDate = g_today;
        refresh_main();
        widget_refresh();
    }
}

/* ======================= 锁屏 / 会话切换隐私保护 ======================= */
// 锁屏或断开控制台时隐藏所有可见窗口与桌面挂件（不修改用户设置），解锁后再恢复。
static bool g_privacyHidden = false;
static bool g_privacyMainVisible = false;
static bool g_privacyDlgVisible = false;
static bool g_privacyHkVisible = false;

static void privacy_hide_for_lock() {
    if (g_privacyHidden) return;
    g_privacyHidden = true;
    g_privacyMainVisible = g_main && IsWindowVisible(g_main);
    g_privacyDlgVisible = g_dlg && IsWindow(g_dlg) && IsWindowVisible(g_dlg);
    g_privacyHkVisible = g_hkWin && IsWindow(g_hkWin) && IsWindowVisible(g_hkWin);
    if (g_popup && IsWindow(g_popup)) ShowWindow(g_popup, SW_HIDE);
    if (g_dlg && IsWindow(g_dlg)) ShowWindow(g_dlg, SW_HIDE);
    if (g_hkWin && IsWindow(g_hkWin)) ShowWindow(g_hkWin, SW_HIDE);
    if (g_main && g_privacyMainVisible) ShowWindow(g_main, SW_HIDE);
    widget_hide_for_lock();
    trim_working_set();
}

static void privacy_restore_after_lock() {
    if (!g_privacyHidden) return;
    g_privacyHidden = false;
    if (g_main && g_privacyMainVisible) ShowWindow(g_main, SW_SHOWNA);
    if (g_dlg && IsWindow(g_dlg) && g_privacyDlgVisible) ShowWindow(g_dlg, SW_SHOW);
    if (g_hkWin && IsWindow(g_hkWin) && g_privacyHkVisible) ShowWindow(g_hkWin, SW_SHOW);
    widget_restore_after_lock();
}

void main_show() {
    if (!g_main) return;
    refresh_today_if_needed();
    bool wasVisible = IsWindowVisible(g_main) != FALSE;
    if (IsIconic(g_main)) ShowWindow(g_main, SW_RESTORE);
    else ShowWindow(g_main, SW_SHOW);
    layout_edits();
    SetForegroundWindow(g_main);
    InvalidateRect(g_main, nullptr, FALSE);
    if (!wasVisible && g_editAdd && g_page == PAGE_TODAY) { /* 不强制抢输入焦点 */ }
}

void main_hide_to_tray() {
    if (!g_main) return;
    ShowWindow(g_main, SW_HIDE);
    release_canvas();
    g_hots.clear();
    g_hoverKey.clear();
    trim_working_set();
    if (!g_set.trayHintShown) {
        g_set.trayHintShown = true;
        save_setting(L"tray_hint", L"1");
        tray_show_balloon(L"日迹还在托盘里运行", L"桌面挂件会继续显示；双击托盘图标可以回到主界面，右键可退出。");
    }
}

void main_quit() {
    if (g_exiting) return;
    g_exiting = true;
    if (g_main) PostMessageW(g_main, WM_CLOSE, 1, 0); // wParam=1 表示真正退出
    // WM_CLOSE 由 MainProc 拦截处理
}
void activate_main_for_exit() {
    g_exiting = true;
    if (g_main) {
        DestroyWindow(g_main);
    }
}

LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_CREATE: {
        g_mainDpi = GetDpiForWindow(h);
        g_scale = g_mainDpi / 96.f;
        // 订阅会话变化（锁屏 / 解锁 / 断开控制台），用于锁屏隐私保护
        WTSRegisterSessionNotification(h, NOTIFY_FOR_THIS_SESSION);
        fonts_ensure();
        init_dates();
        create_edit_controls(h);
        recreate_edit_font();
        layout_edits();
        // 启动时用输入框默认不抢焦点；切到备忘录页时隐藏
        return 0;
    }
    case WM_SIZE:
        if (g_editAdd) layout_edits();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_DPICHANGED: {
        g_mainDpi = HIWORD(wp);
        g_scale = g_mainDpi / 96.f;
        RECT* pr = (RECT*)lp;
        SetWindowPos(h, nullptr, pr->left, pr->top, pr->right - pr->left, pr->bottom - pr->top, SWP_NOZORDER | SWP_NOACTIVATE);
        fonts_free(); g_fontsReady = false; fonts_ensure();
        recreate_edit_font();
        apply_dwm_theme(h);
        layout_edits();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO* mm = (MINMAXINFO*)lp;
        mm->ptMinTrackSize.x = (LONG)lround(960 * S());
        mm->ptMinTrackSize.y = (LONG)lround(640 * S());
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PRINTCLIENT: {
        main_paint((HDC)wp);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        main_paint(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (g_sliderDragging) {
            float mx = GET_X_LPARAM(lp) / S();
            pick_opacity_from_x(mx);
            return 0;
        }
        if (!g_hots.empty()) {
            float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
            Hot* ht = hot_at(mx, my);
            wstring key = ht ? hot_key(ht->kind, ht->id, ht->aux) : L"";
            if (key != g_hoverKey) {
                g_hoverKey = key;
                InvalidateRect(h, nullptr, FALSE);
            }
            if (ht && is_clickable(ht->kind)) SetCursor(LoadCursorW(nullptr, IDC_HAND));
            else SetCursor(LoadCursorW(nullptr, IDC_ARROW));
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
        }
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (!g_sliderDragging && !g_hoverKey.empty()) { g_hoverKey.clear(); InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float mx = GET_X_LPARAM(lp) / S(), my = GET_Y_LPARAM(lp) / S();
        if (g_page == PAGE_SETTINGS) {
            if (mx >= g_opacityTrack.l && mx <= g_opacityTrack.r && my >= g_opacityTrack.t - 6 && my <= g_opacityTrack.b + 6) {
                g_sliderDragging = true; SetCapture(h); pick_opacity_from_x(mx);
                return 0;
            }
        }
        Hot* ht = hot_at(mx, my);
        if (ht) {
            Hot copy = *ht;
            if (is_clickable(copy.kind)) handle_hot(copy);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (g_sliderDragging) {
            g_sliderDragging = false; ReleaseCapture();
            save_setting(L"widget_opacity", tw(g_set.widgetOpacity));
            show_toast(L"挂件透明度：" + tw(g_set.widgetOpacity) + L"%");
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
        ScreenToClient(h, &pt);
        float mx = pt.x / S(), my = pt.y / S();
        int delta = GET_WHEEL_DELTA_WPARAM(wp);
        float step = -(float)delta / 120.f * 72.f;
        // 月历页只有鼠标在详情卡（右侧）上才滚动详情
        bool allow = true;
        if (g_page == PAGE_CALENDAR) {
            float W = client_w_dip();
            float detailX = 228 + (W - 228 - 34) - 300;
            allow = (mx >= detailX - 10);
        }
        if (allow) {
            g_scroll[g_page] += step;
            if (g_scroll[g_page] < 0) g_scroll[g_page] = 0;
            if (g_scroll[g_page] > g_scrollMax[g_page]) g_scroll[g_page] = g_scrollMax[g_page];
            if (g_page == PAGE_MEMOS) layout_edits();
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_SETCURSOR:
        if ((HWND)wp == h && LOWORD(lp) == HTCLIENT) {
            POINT pt; GetCursorPos(&pt); ScreenToClient(h, &pt);
            float mx = pt.x / S(), my = pt.y / S();
            if (g_page == PAGE_SETTINGS && mx >= g_opacityTrack.l && mx <= g_opacityTrack.r && my >= g_opacityTrack.t - 6 && my <= g_opacityTrack.b + 6) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE;
            }
            Hot* ht = hot_at(mx, my);
            if (ht && is_clickable(ht->kind)) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
        }
        break;
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)wp;
        HWND ctl = (HWND)lp;
        SetTextColor(dc, RGB((g_pal.text >> 16) & 255, (g_pal.text >> 8) & 255, g_pal.text & 255));
        SetBkColor(dc, RGB((g_pal.card >> 16) & 255, (g_pal.card >> 8) & 255, g_pal.card & 255));
        (void)ctl;
        return (LRESULT)(g_brCard ? g_brCard : GetStockObject(WHITE_BRUSH));
    }
    case WM_RIJI_EDIT_DONE:
        if (wp == ROLE_ADD) do_add_todo();
        else if (wp == ROLE_MEMO) do_save_memo();
        return 0;
    case WM_RIJI_EDIT_CANCEL:
        if (wp == ROLE_ADD) { if (g_editAdd) SetWindowTextW(g_editAdd, L""); }
        else if (wp == ROLE_MEMO) do_cancel_memo();
        return 0;
    case WM_RIJI_REFRESH: refresh_main(); return 0;
    case WM_RIJI_SHOW: main_show(); return 0;
    case WM_HOTKEY:
        if ((int)wp == HOTKEY_QUICK_ID) quick_capture_start();
        return 0;
    case WM_COMMAND: {
        int id = LOWORD(wp);
        if (id == IDM_OPEN) main_show();
        else if (id == IDM_TOGGLE_WIDGET) {
            g_set.showWidget = !g_set.showWidget;
            save_setting(L"show_widget", g_set.showWidget ? L"1" : L"0");
            widget_set_visible(g_set.showWidget);
            InvalidateRect(h, nullptr, FALSE);
        } else if (id == IDM_EXIT) {
            g_exiting = true;
            DestroyWindow(h);
        }
        return 0;
    }
    case WM_TIMER:
        switch (wp) {
        case TIMER_TOAST:
            KillTimer(h, TIMER_TOAST);
            g_toast.clear();
            InvalidateRect(h, nullptr, FALSE);
            break;
        case TIMER_LAYER:
            if (g_set.showWidget && g_set.widgetLevel == 1) widget_relayer_tick();
            break;
        case TIMER_PICK: {
            KillTimer(h, TIMER_PICK);
            unsigned c = 0;
            bool ok = we_shot_pick_accent(c);
            ShowWindow(g_main, SW_SHOW);
            SetForegroundWindow(g_main);
            if (g_set.showWidget) widget_apply_level();
            InvalidateRect(h, nullptr, FALSE);
            if (ok && c) {
                g_set.accent = hex_from_rgb(c);
                save_setting(L"accent", g_set.accent);
                apply_theme();
                show_toast(L"已从当前壁纸取色：" + g_set.accent + L"，并应用为自定义主色", 3000);
            } else {
                show_toast(L"取色失败：没有截取到可用的画面");
            }
            break;
        }
        case TIMER_MIDNIGHT:
            KillTimer(h, TIMER_MIDNIGHT);
            refresh_today_if_needed();
            reschedule_midnight_timer();
            break;
        }
        return 0;
    case WM_SETTINGCHANGE:
        if (lp) {
            wstring area = (const wchar_t*)lp;
            if (area == L"ImmersiveColorSet") {
                if (g_set.mode == L"system") apply_theme();
            }
        }
        return 0;
    case WM_DISPLAYCHANGE:
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_RIJI_TRAY:
        if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == WM_LBUTTONUP) { main_show(); return 0; }
        if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_CONTEXTMENU) {
            HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING, IDM_OPEN, L"打开主界面");
            SetMenuDefaultItem(menu, IDM_OPEN, FALSE);
            AppendMenuW(menu, MF_STRING | (g_set.showWidget ? MF_CHECKED : 0), IDM_TOGGLE_WIDGET, L"显示桌面挂件");
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, IDM_EXIT, L"退出日迹");
            POINT pt; GetCursorPos(&pt);
            SetForegroundWindow(h);
            int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, pt.x, pt.y, 0, h, nullptr);
            DestroyMenu(menu);
            PostMessageW(h, WM_NULL, 0, 0);
            if (cmd) PostMessageW(h, WM_COMMAND, cmd, 0);
            return 0;
        }
        return 0;
    case WM_WTSSESSION_CHANGE:
        if (wp == WTS_SESSION_LOCK || wp == WTS_CONSOLE_DISCONNECT || wp == WTS_REMOTE_DISCONNECT) {
            privacy_hide_for_lock();
        } else if (wp == WTS_SESSION_UNLOCK || wp == WTS_CONSOLE_CONNECT || wp == WTS_REMOTE_CONNECT) {
            privacy_restore_after_lock();
        }
        return 0;
    case WM_CLOSE:
        if (!wp && !g_exiting) { main_hide_to_tray(); return 0; }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        WTSUnRegisterSessionNotification(h);
        if (g_hkRegistered) { UnregisterHotKey(h, HOTKEY_QUICK_ID); g_hkRegistered = false; }
        release_canvas();
        if (g_widget) { widget_destroy(); }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}




