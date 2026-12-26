// 日迹 · 主题与调色板
#include "app.h"

bool system_is_dark() {
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0, KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) return false;
    DWORD v = 1, sz = sizeof(v), type = 0;
    RegQueryValueExW(k, L"AppsUseLightTheme", nullptr, &type, (LPBYTE)&v, &sz);
    RegCloseKey(k);
    return v == 0;
}

const vector<PresetInfo>& theme_presets() {
    static const vector<PresetInfo> v = {
        { L"warm",   L"暖纸",   L"米白 · 陶土橙", 0xD97757, 0xF9E9E1, 0xBC5B3C },
        { L"sea",    L"海盐蓝", L"清透 · 雾蓝",   0x4A8DB7, 0xE1F0F8, 0x33749C },
        { L"matcha", L"抹茶绿", L"安静 · 浅绿",   0x5E9A6E, 0xE3F1E5, 0x457D58 },
        { L"sakura", L"樱粉",   L"柔和 · 粉黛",   0xD4738C, 0xFBE6EB, 0xB3566F },
        { L"ink",    L"夜墨",   L"冷调 · 靛蓝",   0x5B6CD4, 0xE7E9FB, 0x4352B8 },
    };
    return v;
}

static unsigned preset_dark_accent(const wstring& id, unsigned& deep) {
    if (id == L"sea")    { deep = 0x95C7E8; return 0x6FAED6; }
    if (id == L"matcha") { deep = 0xA6D6B2; return 0x82BF92; }
    if (id == L"sakura") { deep = 0xF4B8C6; return 0xE695A9; }
    if (id == L"ink")    { deep = 0xAFB9FF; return 0x8C9BFF; }
    deep = 0xF2AC92; return 0xE28C6D;
}

void apply_theme(bool repaint) {
    Palette p;
    bool dark = (g_set.mode == L"dark") || (g_set.mode == L"system" && system_is_dark());
    g_effectiveDark = dark;
    p.dark = dark;
    const auto& presets = theme_presets();
    const PresetInfo* pi = &presets[0];
    for (const auto& x : presets) if (g_set.theme == x.id) { pi = &x; break; }

    unsigned accent = pi->accent, deep = pi->deep, soft = pi->soft, tint = mixc(pi->accent, 0xFFFFFF, 0.93f);
    if (!dark) {
        p.card = 0xFFFFFF; p.sideActive = 0xFFFFFF; p.onAccent = 0xFFFFFF;
        p.blue = 0x5B8DEF; p.green = 0x4F9D69; p.amber = 0xE2A03F;
        p.danger = 0xC25A41; p.dangerSoft = 0xFBEAE5; p.done = 0xB6ADA0;
        if (g_set.theme == L"sea") {
            p.bg = 0xF7FAFC; p.side = 0xEAF2F7; p.border = 0xD8E5EE; p.line = 0xE1EBF2; p.lineSoft = 0xEDF4F8;
            p.text = 0x25313B; p.textSoft = 0x4E5F6E; p.muted = 0x7F91A0; p.faint = 0xAEBECB;
        } else if (g_set.theme == L"matcha") {
            p.bg = 0xF8FAF5; p.side = 0xEBF2E6; p.border = 0xDCE6D5; p.line = 0xE5EDDF; p.lineSoft = 0xF0F5EC;
            p.text = 0x2B352C; p.textSoft = 0x4F5F51; p.muted = 0x829183; p.faint = 0xB4C1B5;
        } else if (g_set.theme == L"sakura") {
            p.bg = 0xFDF9FA; p.side = 0xF8EDF0; p.border = 0xF0DEE3; p.line = 0xF5E6EA; p.lineSoft = 0xFBF1F4;
            p.text = 0x3A2C31; p.textSoft = 0x5F4C53; p.muted = 0x97838A; p.faint = 0xC9B8BF;
        } else if (g_set.theme == L"ink") {
            p.bg = 0xF7F8FB; p.side = 0xECEFF6; p.border = 0xDCE1EB; p.line = 0xE3E7F0; p.lineSoft = 0xEEF1F7;
            p.text = 0x262A35; p.textSoft = 0x4E5463; p.muted = 0x80879A; p.faint = 0xB0B6C6;
            p.blue = 0x5B6CD4;
        } else {
            p.bg = 0xFCFAF6; p.side = 0xF3EDE3; p.border = 0xE8E0D4; p.line = 0xEDE5DA; p.lineSoft = 0xF4EEE5;
            p.text = 0x322E28; p.textSoft = 0x5D564C; p.muted = 0x8E8578; p.faint = 0xB8AFA2;
        }
        tint = mixc(accent, p.card, 0.93f);
    } else {
        p.bg = 0x15171C; p.card = 0x20242C; p.side = 0x1A1D24; p.sideActive = 0x2B303C;
        p.border = 0x2D333F; p.line = 0x2A303B; p.lineSoft = 0x232830;
        p.text = 0xECEAE4; p.textSoft = 0xB6B3AC; p.muted = 0x83817C; p.faint = 0x5C5B58;
        p.onAccent = 0xFFFFFF; p.blue = 0x6F9BF0; p.green = 0x5FB07C; p.amber = 0xE5AE5A;
        p.danger = 0xE07A62; p.dangerSoft = 0x3D2823; p.done = 0x6E6B65;
        accent = preset_dark_accent(g_set.theme, deep);
        soft = mixc(accent, p.card, 0.80f);
        tint = mixc(accent, p.bg, 0.90f);
    }
    if (!g_set.accent.empty()) {
        unsigned c = rgb_from_hex(g_set.accent, 0);
        if (c) {
            accent = c;
            if (dark) { deep = lighten_c(c, 0.20f); soft = mixc(c, p.card, 0.80f); tint = mixc(c, p.bg, 0.90f); }
            else { deep = darken_c(c, 0.14f); soft = mixc(c, p.card, 0.84f); tint = mixc(c, p.card, 0.93f); }
        }
    }
    p.accent = accent; p.accentDeep = deep; p.accentSoft = soft; p.accentTint = tint;
    g_pal = p;

    if (g_brCard) { DeleteObject(g_brCard); g_brCard = nullptr; }
    if (g_brBg) { DeleteObject(g_brBg); g_brBg = nullptr; }
    auto rgbref = [](unsigned c) { return RGB((c >> 16) & 255, (c >> 8) & 255, c & 255); };
    g_brCard = CreateSolidBrush(rgbref(g_pal.card));
    g_brBg = CreateSolidBrush(rgbref(g_pal.bg));

    if (g_main) {
        apply_dwm_theme(g_main);
        if (repaint) InvalidateRect(g_main, nullptr, FALSE);
    }
    widget_refresh();
}