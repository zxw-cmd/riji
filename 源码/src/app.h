// 日迹 · 共享声明与全局状态
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <wtsapi32.h>
#include <gdiplus.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <ctime>

using std::wstring;
using std::vector;

/* ---------- 消息与命令 ID ---------- */
#define WM_RIJI_TRAY            (WM_APP + 1)
#define WM_RIJI_SHOW            (WM_APP + 2)
#define WM_RIJI_EDIT_DONE       (WM_APP + 3)
#define WM_RIJI_EDIT_CANCEL     (WM_APP + 4)
#define WM_RIJI_REFRESH         (WM_APP + 5)
#define IDM_OPEN                2001
#define IDM_EXIT                2002
#define IDM_TOGGLE_WIDGET       2003
#define IDC_ADDEDIT             1001
#define IDC_MEMOEDIT            1002
#define IDI_APP                 101
#define HOTKEY_QUICK_ID         1
enum { ROLE_ADD = 1, ROLE_MEMO = 2, ROLE_DLG = 3 };
#define WM_DLG_OK               (WM_APP + 10)
#define WM_DLG_CANCEL           (WM_APP + 11)
#define TIMER_LAYER             1
#define TIMER_MIDNIGHT          2
#define TIMER_PICK              3
#define TIMER_TOAST             4

/* ---------- 数据模型 ---------- */
struct Todo {
    long long id = 0;
    wstring text;
    wstring due;             // YYYY-MM-DD 计划日期
    bool done = false;
    wstring completedDate;   // YYYY-MM-DD 完成日期
    long long completedTs = 0; // unix 毫秒
    wstring created;         // YYYY-MM-DD HH:MM:SS
    int sortOrder = 0;
};
struct Memo {
    long long id = 0;
    wstring text;
    bool pinned = false;
    wstring created;         // YYYY-MM-DD HH:MM:SS
    wstring updated;
};

// 桌面挂件最多显示的待办条数（设置页可调，超出部分在挂件上用滚轮查看）
constexpr int WIDGET_ROWS_MIN = 3;
constexpr int WIDGET_ROWS_MAX = 8;
constexpr int WIDGET_ROWS_DEFAULT = 5;
inline int clamp_widget_rows(int n) {
    return n < WIDGET_ROWS_MIN ? WIDGET_ROWS_MIN : (n > WIDGET_ROWS_MAX ? WIDGET_ROWS_MAX : n);
}

struct Settings {
    wstring theme = L"warm";   // warm / sea / matcha / sakura / ink
    wstring accent;            // "" = 用预设色；否则 "#RRGGBB" 自定义主色
    wstring mode = L"system";  // light / dark / system
    bool showWidget = true;
    int widgetLevel = 0;       // 0 始终置顶；1 贴到桌面
    int widgetOpacity = 90;    // 40..100
    int widgetRows = WIDGET_ROWS_DEFAULT; // 挂件最多显示的待办条数：3..8
    bool widgetLocked = false; // 锁定挂件位置（禁用空白处拖动，勾选/双击/右键仍可用）
    int widgetX = -1, widgetY = -1; // 屏幕物理像素，-1 表示默认右上角
    bool wpCoexist = true;
    bool wpControl = true;
    bool wpPick = false;
    bool autostart = false;
    bool trayHintShown = false;
    bool wePaused = false;
    int quickMod = 3;            // 全局快捷录入修饰键：1 Alt / 2 Ctrl / 4 Shift / 8 Win
    int quickVk = 0x20;          // 虚拟键码，默认 VK_SPACE
};

/* ---------- 调色板 ---------- */
struct Palette {
    unsigned bg = 0xFCFAF6, card = 0xFFFFFF, side = 0xF3EDE3, sideActive = 0xFFFFFF;
    unsigned border = 0xE8E0D4, line = 0xEDE5DA, lineSoft = 0xF4EEE5;
    unsigned text = 0x322E28, textSoft = 0x5D564C, muted = 0x8E8578, faint = 0xB8AFA2;
    unsigned accent = 0xD97757, accentDeep = 0xBC5B3C, accentSoft = 0xF9E9E1, accentTint = 0xFDF3EE;
    unsigned onAccent = 0xFFFFFF;
    unsigned blue = 0x5B8DEF, green = 0x4F9D69, amber = 0xE2A03F;
    unsigned danger = 0xC25A41, dangerSoft = 0xFBEAE5;
    unsigned done = 0xB6ADA0;
    bool dark = false;
};

/* ---------- 全局状态 ---------- */
inline HINSTANCE g_inst = nullptr;
inline HWND g_main = nullptr;
inline HWND g_widget = nullptr;
inline UINT_PTR g_gdiToken = 0;
inline UINT g_msgTaskbarCreated = 0;
inline wstring g_exePath, g_dataDir, g_dbPath;
inline wstring g_exeDir, g_defaultDataDir, g_cfgPath; // 程序目录、默认数据目录（<exe目录>\数据）、数据位置指针文件（riji.cfg）
inline bool g_customDataDir = false;                   // 是否使用了自定义数据位置
inline vector<Todo> g_todos;
inline vector<Memo> g_memos;
inline Settings g_set;
inline Palette g_pal;
inline bool g_effectiveDark = false;
inline float g_scale = 1.f;      // 主窗口 DPI / 96
inline int g_mainDpi = 96;
inline bool g_exiting = false;
inline int g_page = 0;
inline wstring g_today, g_addDate, g_selDate;
inline HBRUSH g_brCard = nullptr, g_brBg = nullptr; // EDIT 控件底色画刷（随主题更新）

/* ---------- 页面与交互热区 ---------- */
enum Page { PAGE_TODAY = 0, PAGE_CALENDAR = 1, PAGE_MEMOS = 2, PAGE_SETTINGS = 3 };
enum HotKind {
    HK_NONE = 0, HK_NAV, HK_FIX_WIDGET, HK_ADD_DATE, HK_ADD_BTN, HK_TODO_CHECK, HK_TODO_MENU, HK_ROW_HOVER,
    HK_CAL_PREV, HK_CAL_NEXT, HK_CAL_TODAY, HK_CAL_DAY, HK_DETAIL_CHECK,
    HK_MEMO_ADD, HK_MEMO_CANCEL, HK_MEMO_SAVE, HK_MEMO_CARD, HK_MEMO_PIN, HK_MEMO_EDIT, HK_MEMO_DEL,
    HK_SET_PRESET, HK_SET_COLOR, HK_SET_COLOR_RESET, HK_SET_MODE, HK_SET_TOGGLE, HK_SET_LEVEL,
    HK_SET_OPACITY, HK_SET_ROWS, HK_SET_WE_TEST, HK_SET_BTN
};
enum { BTN_WP_PICK = 1, BTN_OPEN_DATA = 2, BTN_CHANGE_DATA = 3, BTN_RESET_DATA = 4, BTN_EDIT_HOTKEY = 5 };
enum { TG_WIDGET = 1, TG_AUTOSTART = 2, TG_WP_COEXIST = 3, TG_WP_CONTROL = 4, TG_WP_PICK = 5 };

struct RF { float l, t, r, b; };
inline bool rf_has(const RF& r, float x, float y) { return x >= r.l && x < r.r && y >= r.t && y < r.b; }
inline RF rf_make(float l, float t, float w, float h) { return RF{ l, t, l + w, t + h }; }

struct Hot { RF rc; int kind = 0; long long id = 0; int aux = 0; };
inline vector<Hot> g_hots;
inline wstring g_hoverKey;
inline bool g_inHotPaint = false;

/* ---------- 时间/字符串工具 ---------- */
inline float S() { return g_scale; }
int days_from_civil(int y, int m, int d);
void civil_from_days(int z, int& y, int& m, int& d);
int today_days();
wstring date_from_days(int z);
int days_of_date(const wstring& ds);
wstring today_string();
wstring now_string();
wstring weekday_full(const wstring& ds);
wstring weekday_short(const wstring& ds);
wstring md_text(const wstring& ds);
wstring rel_day(const wstring& ds);
wstring hm_from_ts(long long ts, bool with_seconds = false);
wstring date_from_ts(long long ts);
long long now_ms();
wstring u8_to_w(const std::string& s);
std::string w_to_u8(const wstring& s);
wstring trim_ws(const wstring& s);
unsigned rgb_from_hex(const wstring& s, unsigned fallback = 0);
wstring hex_from_rgb(unsigned c);
unsigned mixc(unsigned a, unsigned b, float t); // t=1 取 b
unsigned darken_c(unsigned c, float t);
unsigned lighten_c(unsigned c, float t);

/* ---------- GDI+ 颜色/绘制辅助（ui.cpp） ---------- */
inline Gdiplus::Color GC(unsigned rgb, int a = 255) {
    return Gdiplus::Color((BYTE)a, (BYTE)((rgb >> 16) & 255), (BYTE)((rgb >> 8) & 255), (BYTE)(rgb & 255));
}
struct Fonts {
    Gdiplus::FontFamily* ff = nullptr;
    Gdiplus::Font *h1 = nullptr, *h2 = nullptr, *card = nullptr, *brand = nullptr;
    Gdiplus::Font *body = nullptr, *bodyB = nullptr, *bodyS = nullptr, *small = nullptr, *smallB = nullptr, *tiny = nullptr;
    Gdiplus::Font *btn = nullptr, *cal = nullptr, *calB = nullptr, *dateBig = nullptr;
};
inline Fonts g_fonts;
void fonts_init(float s);
void fonts_free();
void fill_round(Gdiplus::Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha = 255);
void fill_rect(Gdiplus::Graphics& g, float x, float y, float w, float h, unsigned rgb, int alpha = 255);
void stroke_round(Gdiplus::Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha = 255, float lw = 1.f);
void stroke_line(Gdiplus::Graphics& g, float x1, float y1, float x2, float y2, unsigned rgb, int alpha = 255, float lw = 1.f);
void stroke_dash_round(Gdiplus::Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha = 255, float lw = 1.2f);
enum { HA_LEFT = 0, HA_CENTER = 1, HA_RIGHT = 2, VA_TOP = 0, VA_MID = 1, VA_BOT = 2 };
void txt(Gdiplus::Graphics& g, const wstring& s, Gdiplus::Font* f, unsigned rgb, float x, float y, float w, float h,
         int ha = HA_LEFT, int va = VA_TOP, int alpha = 255, bool wrap = false, bool ellipsis = true);
float text_w(Gdiplus::Graphics& g, const wstring& s, Gdiplus::Font* f);
float text_h(Gdiplus::Graphics& g, const wstring& s, Gdiplus::Font* f, float maxW, bool wrap = true);
void draw_tick(Gdiplus::Graphics& g, float cx, float cy, float rad, unsigned rgb, float lw = 2.f, int alpha = 255);
void draw_circle_check(Gdiplus::Graphics& g, float cx, float cy, float rad, bool checked, unsigned borderCol, unsigned fillChecked, unsigned tickCol, float lw = 1.8f, int alpha = 255);
void draw_chevron(Gdiplus::Graphics& g, float cx, float cy, float size, int dir, unsigned rgb, float lw = 1.8f, int alpha = 255); // dir: 0 left, 1 right, 2 down
void draw_plus(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, float lw = 1.8f, int alpha = 255);
void draw_icon_today(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha = 255);
void draw_icon_cal(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha = 255);
void draw_icon_memo(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha = 255);
void draw_icon_settings(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha = 255);
void draw_icon_pin(Gdiplus::Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha = 255);
void draw_switch(Gdiplus::Graphics& g, float x, float y, float w, float h, bool on, unsigned onCol, unsigned offCol, unsigned knobCol);
void draw_pill(Gdiplus::Graphics& g, float x, float y, const wstring& text, Gdiplus::Font* f, unsigned bgCol, unsigned fgCol, float padX = 8.f, float h = 20.f, int alpha = 255);
float pill_w(Gdiplus::Graphics& g, const wstring& text, Gdiplus::Font* f, float padX = 8.f);

/* ---------- 主题（theme.cpp） ---------- */
bool system_is_dark();
void apply_theme(bool repaint = true);
struct PresetInfo { const wchar_t* id; const wchar_t* name; const wchar_t* tag; unsigned accent; unsigned soft; unsigned deep; };
const vector<PresetInfo>& theme_presets();

/* ---------- 数据层（db.cpp） ---------- */
bool db_open();
void db_close();
void db_load_all();
void db_load_settings();
void save_setting(const wstring& key, const wstring& val);
Todo* find_todo(long long id);
Memo* find_memo(long long id);
long long db_add_todo(const wstring& text, const wstring& due);
void db_toggle_todo(long long id); // 自动切换完成/取消
void db_set_todo_done(long long id, bool done);
void db_update_todo_text(long long id, const wstring& text);
void db_update_todo_due(long long id, const wstring& due);
void db_delete_todo(long long id);
long long db_add_memo(const wstring& text);
void db_update_memo(long long id, const wstring& text);
void db_set_memo_pin(long long id, bool pinned);
void db_delete_memo(long long id);

/* ---------- 主窗口（main_window.cpp） ---------- */
void fonts_ensure();
void release_canvas();
void main_show();
void main_hide_to_tray();
void main_quit();
void refresh_main();
void on_data_changed();
void show_toast(const wstring& msg, UINT ms = 2200);
void apply_dwm_theme(HWND h);
bool is_hover(int kind, long long id = 0, int aux = 0);
wstring hot_key(int kind, long long id, int aux);
LRESULT CALLBACK MainProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT CALLBACK DatePopupProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT CALLBACK DialogProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT CALLBACK HotkeyProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
void hotkey_init();
bool hotkey_is_registered();
wstring hotkey_text();

/* ---------- 桌面挂件（widget.cpp） ---------- */
void widget_create();
void widget_destroy();
void widget_refresh();
void widget_apply_level();
void widget_relayer_tick();
void widget_set_visible(bool vis);
void widget_opacity_changed();
void widget_rows_changed();
void widget_hide_for_pick();
void widget_restore_after_pick();
void widget_hide_for_lock();
void widget_restore_after_lock();
void invalidate_we_running_cache();
bool we_running_fresh();
LRESULT CALLBACK WidgetWndProc(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT CALLBACK WidgetTipProc(HWND h, UINT m, WPARAM wp, LPARAM lp);

/* ---------- 壁纸联动（wallpaper.cpp） ---------- */
wstring we_detect_path(bool* running = nullptr);
bool we_control(const wchar_t* cmd);
bool we_shot_pick_accent(unsigned& rgbOut);
bool we_is_running();

/* ---------- 杂项（main.cpp） ---------- */
void trim_working_set();
void tray_add();
void tray_remove();
void tray_update_tip();
void tray_show_balloon(const wchar_t* title, const wchar_t* text);
void apply_autostart(bool enable);
void reschedule_midnight_timer();
void start_wallpaper_pick();
bool start_wallpaper_control(const wchar_t* cmd);
bool data_change_dir(const wstring& newDir, wstring& err); // 迁移数据到新目录（也用于恢复默认位置）

