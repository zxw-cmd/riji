// 日迹 · 程序入口：单实例、托盘、开机自启、壁纸取色/控制编排、消息循环
#include "app.h"

static NOTIFYICONDATAW g_nid = {};
static bool g_trayAdded = false;
static HANDLE g_singleMutex = nullptr;
static bool g_startHidden = false;
static bool g_wePausedLocal = false;

void trim_working_set() {
    SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1);
}

/* ======================= 托盘 ======================= */
void tray_add() {
    if (!g_main) return;
    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_main;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_nid.uCallbackMessage = WM_RIJI_TRAY;
    HICON ic = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!ic) ic = LoadIconW(nullptr, IDI_APPLICATION);
    g_nid.hIcon = ic;
    wcscpy_s(g_nid.szTip, L"日迹 · 桌面待办与备忘录");
    g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
    if (!g_trayAdded) {
        // Explorer 尚未就绪时等 TaskbarCreated 后再加
    }
}
void tray_remove() {
    if (g_trayAdded) { Shell_NotifyIconW(NIM_DELETE, &g_nid); g_trayAdded = false; }
}
void tray_update_tip() {
    if (!g_trayAdded) return;
    int openCnt = 0;
    wstring today = today_string();
    for (const auto& t : g_todos) if (!t.done && t.due <= today) openCnt++;
    wstring tip = L"日迹 · 今日还有 " + std::to_wstring(openCnt) + L" 项待完成";
    wcscpy_s(g_nid.szTip, tip.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}
void tray_show_balloon(const wchar_t* title, const wchar_t* text) {
    if (!g_trayAdded) return;
    NOTIFYICONDATAW n = g_nid;
    n.uFlags = NIF_INFO;
    n.dwInfoFlags = NIIF_INFO;
    wcscpy_s(n.szInfoTitle, title);
    wcscpy_s(n.szInfo, text);
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

/* ======================= 开机自启 ======================= */
void apply_autostart(bool enable) {
    HKEY k = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    if (enable) {
        wstring v = L"\"" + g_exePath + L"\" --autostart";
        RegSetValueExW(k, L"Riji", 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(k, L"Riji");
    }
    RegCloseKey(k);
}

/* ======================= 午夜换日定时器 ======================= */
void reschedule_midnight_timer() {
    if (!g_main) return;
    SYSTEMTIME st; GetLocalTime(&st);
    long secs = (long)(23 - st.wHour) * 3600 + (long)(59 - st.wMinute) * 60 + (long)(60 - st.wSecond);
    DWORD ms = (DWORD)secs * 1000u + 400u;
    if (ms < 1500u) ms = 1500u;
    SetTimer(g_main, TIMER_MIDNIGHT, ms, nullptr);
}

/* ======================= 壁纸联动编排（主窗） ======================= */
void start_wallpaper_pick() {
    if (!g_main) return;
    widget_hide_for_pick(); // 隐藏主窗与挂件，露出桌面壁纸
    SetTimer(g_main, TIMER_PICK, 420, nullptr);
}
bool start_wallpaper_control(const wchar_t* cmd) {
    bool running = false;
    wstring exe = we_detect_path(&running);
    if (exe.empty() || !running) return false;
    bool ok = we_control(cmd);
    if (ok) {
        if (wcscmp(cmd, L"pause") == 0) { g_wePausedLocal = true; g_set.wePaused = true; save_setting(L"we_paused", L"1"); }
        else if (wcscmp(cmd, L"play") == 0) { g_wePausedLocal = false; g_set.wePaused = false; save_setting(L"we_paused", L"0"); }
        invalidate_we_running_cache();
    }
    return ok;
}

/* ======================= 数据目录与自定义位置 ======================= */
static wstring normalize_dir(wstring p) {
    for (auto& c : p) if (c == L'/') c = L'\\';
    while (p.size() > 3 && !p.empty() && p.back() == L'\\') p.pop_back();
    return p;
}
static wstring parent_dir(const wstring& p) {
    size_t s = p.find_last_of(L"\\/");
    return (s == wstring::npos) ? wstring(L".") : p.substr(0, s);
}
static bool mkdir_recursive(const wstring& dir) {
    if (dir.empty()) return false;
    DWORD a = GetFileAttributesW(dir.c_str());
    if (a != INVALID_FILE_ATTRIBUTES) return (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    size_t pos = dir.find_last_of(L'\\');
    if (pos != wstring::npos && pos > 2) mkdir_recursive(dir.substr(0, pos));
    if (CreateDirectoryW(dir.c_str(), nullptr)) return true;
    a = GetFileAttributesW(dir.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}
static bool dir_writable(const wstring& dir, bool create) {
    if (create && !mkdir_recursive(dir)) return false;
    wchar_t probe[MAX_PATH * 4] = {};
    if (!GetTempFileNameW(dir.c_str(), L"rj", 0, probe)) return false;
    DeleteFileW(probe);
    return true;
}
static wstring read_custom_data_dir() {
    wchar_t buf[MAX_PATH * 4] = {};
    GetPrivateProfileStringW(L"riji", L"data_dir", L"", buf, MAX_PATH * 4, g_cfgPath.c_str());
    return normalize_dir(trim_ws(buf));
}
static void ensure_unicode_ini(const wstring& path) {
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        const unsigned char head[] = { 0xFF, 0xFE, '[', 0, 'r', 0, 'i', 0, 'j', 0, 'i', 0, ']', 0, '\r', 0, '\n', 0 }; // UTF-16 LE：BOM + [riji]
        DWORD written = 0;
        WriteFile(h, head, sizeof(head), &written, nullptr);
        CloseHandle(h);
    }
}
static void write_custom_data_dir(const wstring& dir) {
    if (dir.empty() || _wcsicmp(dir.c_str(), g_defaultDataDir.c_str()) == 0) {
        WritePrivateProfileStringW(L"riji", L"data_dir", nullptr, g_cfgPath.c_str());
        DeleteFileW(g_cfgPath.c_str()); // 指针文件里只有这一项，恢复默认后直接删除，不留垃圾
    } else {
        ensure_unicode_ini(g_cfgPath);
        WritePrivateProfileStringW(L"riji", L"data_dir", dir.c_str(), g_cfgPath.c_str());
    }
}

// 把数据迁移到新目录；newDir == g_defaultDataDir 时等于「恢复默认位置」
bool data_change_dir(const wstring& rawDir, wstring& err) {
    wstring newDir = normalize_dir(trim_ws(rawDir));
    if (newDir.empty()) { err = L"路径不能为空"; return false; }
    if (_wcsicmp(newDir.c_str(), g_dataDir.c_str()) == 0) return true;
    if (newDir.size() <= 3) { err = L"请不要直接使用磁盘根目录，请指定一个文件夹"; return false; }
    if (newDir.size() > g_dataDir.size() && _wcsnicmp(newDir.c_str(), g_dataDir.c_str(), g_dataDir.size()) == 0 && newDir[g_dataDir.size()] == L'\\') {
        err = L"不能把数据放进当前数据文件夹的内部"; return false;
    }
    if (!mkdir_recursive(newDir)) { err = L"无法创建该文件夹（路径无效或没有权限）"; return false; }
    wstring probePath = newDir + L"\\~riji_write_test.tmp";
    HANDLE hf = CreateFileW(probePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (hf == INVALID_HANDLE_VALUE) { err = L"该文件夹不可写（没有权限）"; return false; }
    CloseHandle(hf);
    wstring destDb = newDir + L"\\riji.db";
    if (GetFileAttributesW(destDb.c_str()) != INVALID_FILE_ATTRIBUTES) { err = L"目标文件夹里已经有 riji.db，请换一个空文件夹"; return false; }

    wstring oldDir = g_dataDir, oldDb = g_dbPath;
    db_close();
    if (GetFileAttributesW(oldDb.c_str()) != INVALID_FILE_ATTRIBUTES) {
        bool moved = false;
        for (int tries = 0; tries < 6 && !moved; tries++) {
            if (MoveFileExW(oldDb.c_str(), destDb.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH)) moved = true;
            else Sleep(40);
        }
        if (!moved) { db_open(); err = L"移动数据文件失败（文件可能被占用）"; return false; }
    }
    DeleteFileW((oldDb + L"-journal").c_str());
    g_dataDir = newDir; g_dbPath = destDb;
    if (!db_open()) {
        // 打不开就回滚，保证原数据不丢
        MoveFileExW(destDb.c_str(), oldDb.c_str(), MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH);
        g_dataDir = oldDir; g_dbPath = oldDb;
        db_open();
        err = L"无法在新位置打开数据文件，已恢复原位置";
        return false;
    }
    write_custom_data_dir(newDir);
    g_customDataDir = _wcsicmp(newDir.c_str(), g_defaultDataDir.c_str()) != 0;
    db_load_settings();
    db_load_all();
    return true;
}

/* ======================= 窗口类注册 ======================= */
static bool register_classes() {
    WNDCLASSEXW wc = { sizeof(wc) };
    HICON big = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    HICON small = (HICON)LoadImageW(g_inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    if (!big) big = LoadIconW(nullptr, IDI_APPLICATION);
    if (!small) small = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hInstance = g_inst;
    wc.hIcon = big; wc.hIconSm = small;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"RijiMainClass";
    wc.lpfnWndProc = MainProc;
    wc.style = CS_DBLCLKS;
    if (!RegisterClassExW(&wc)) return false;

    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WidgetWndProc;
    wc.lpszClassName = L"RijiWidgetClass";
    wc.hIcon = nullptr; wc.hIconSm = nullptr;
    if (!RegisterClassExW(&wc)) return false;

    wc.style = 0;
    wc.lpfnWndProc = DatePopupProc;
    wc.lpszClassName = L"RijiDatePopupClass";
    if (!RegisterClassExW(&wc)) return false;

    wc.style = 0;
    wc.lpfnWndProc = WidgetTipProc;
    wc.lpszClassName = L"RijiWidgetTipClass";
    if (!RegisterClassExW(&wc)) return false;

    wc.style = 0;
    wc.lpfnWndProc = DialogProc;
    wc.lpszClassName = L"RijiDialogClass";
    if (!RegisterClassExW(&wc)) return false;

    wc.style = 0;
    wc.lpfnWndProc = HotkeyProc;
    wc.lpszClassName = L"RijiHotkeyClass";
    if (!RegisterClassExW(&wc)) return false;
    return true;
}

/* ======================= 入口 ======================= */
int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR lpCmdLine, int) {
    // DPI 感知：按显示器 DPI 精确绘制（200% 缩放下也清晰）
    typedef BOOL (WINAPI *SetCtxFn)(DPI_AWARENESS_CONTEXT);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    if (u32) {
        auto setCtx = (SetCtxFn)GetProcAddress(u32, "SetProcessDpiAwarenessContext");
        if (setCtx) { if (!setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) setCtx(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE); }
        else SetProcessDPIAware();
    } else SetProcessDPIAware();

    g_inst = hInst;

    // 单实例：已有实例则唤起它的主窗口
    g_singleMutex = CreateMutexW(nullptr, TRUE, L"Local\\RijiMemoApp_SingleInstance_v1");
    if (g_singleMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND exist = FindWindowW(L"RijiMainClass", nullptr);
        if (exist) PostMessageW(exist, WM_RIJI_SHOW, 0, 0);
        CloseHandle(g_singleMutex);
        return 0;
    }

    // 路径：数据默认放在 <exe 所在目录>\数据；可在设置里改到任意文件夹（记在同目录的 riji.cfg 指针文件里）
    wchar_t buf[MAX_PATH * 2] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH * 2);
    g_exePath = buf;
    g_exeDir = parent_dir(g_exePath);
    g_defaultDataDir = g_exeDir + L"\\数据";
    g_cfgPath = g_exeDir + L"\\riji.cfg";
    wstring legacyDir;
    {
        PWSTR appdata = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appdata)) && appdata) {
            legacyDir = wstring(appdata) + L"\\日迹";
            CoTaskMemFree(appdata);
        } else {
            wchar_t tmp[MAX_PATH * 2] = {};
            GetTempPathW(MAX_PATH * 2, tmp);
            legacyDir = wstring(tmp) + L"日迹";
        }
    }
    wstring customDir = read_custom_data_dir();
    bool portableOk = dir_writable(g_defaultDataDir, true);
    if (!customDir.empty() && _wcsicmp(customDir.c_str(), g_defaultDataDir.c_str()) != 0 && dir_writable(customDir, true)) {
        // 用户自定义的数据位置（找不到或不可写时自动回退到默认位置）
        g_dataDir = customDir;
        g_customDataDir = true;
    } else if (portableOk) {
        g_dataDir = g_defaultDataDir;
        g_customDataDir = false;
        wstring newDb = g_dataDir + L"\\riji.db", oldDb = legacyDir + L"\\riji.db";
        if (GetFileAttributesW(newDb.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(oldDb.c_str()) != INVALID_FILE_ATTRIBUTES) {
            // 旧版本数据（%APPDATA%\日迹）自动搬家到软件目录；移动失败则退回复制
            if (!MoveFileExW(oldDb.c_str(), newDb.c_str(), MOVEFILE_COPY_ALLOWED)) CopyFileW(oldDb.c_str(), newDb.c_str(), FALSE);
            RemoveDirectoryW(legacyDir.c_str()); // 仅在旧目录已空时会成功，失败也无妨
        }
    } else {
        g_dataDir = legacyDir; // 软件目录只读（如 Program Files）时回退到用户数据目录
        g_customDataDir = false;
    }
    g_dbPath = g_dataDir + L"\\riji.db";

    g_startHidden = (lpCmdLine && wcsstr(lpCmdLine, L"--autostart") != nullptr);

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput gi;
    Gdiplus::GdiplusStartup(&g_gdiToken, &gi, nullptr);

    // 数据
    bool dbOk = db_open();
    if (dbOk) { db_load_settings(); db_load_all(); }
    g_mainDpi = GetDpiForSystem();
    g_scale = g_mainDpi / 96.f;
    apply_theme(false);

    if (!register_classes()) {
        MessageBoxW(nullptr, L"窗口类注册失败，程序无法启动。", L"日迹", MB_ICONERROR);
        return 1;
    }

    // 主窗口：默认 1120×740 DIP，居中
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int winW = (int)lround(1120 * g_scale), winH = (int)lround(740 * g_scale);
    RECT wr = { 0, 0, winW, winH };
    AdjustWindowRectExForDpi(&wr, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, FALSE, 0, g_mainDpi);
    int ww = wr.right - wr.left, wh = wr.bottom - wr.top;
    int wx = wa.left + ((wa.right - wa.left) - ww) / 2;
    int wy = wa.top + ((wa.bottom - wa.top) - wh) / 2;
    if (wy < wa.top) wy = wa.top;
    g_main = CreateWindowExW(WS_EX_APPWINDOW, L"RijiMainClass", L"日迹", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        wx, wy, ww, wh, nullptr, nullptr, g_inst, nullptr);
    if (!g_main) {
        MessageBoxW(nullptr, L"主窗口创建失败。", L"日迹", MB_ICONERROR);
        return 1;
    }
    apply_dwm_theme(g_main);
    hotkey_init(); // 注册全局快捷录入热键
    tray_add();
    widget_create();
    reschedule_midnight_timer();
    if (g_set.autostart) apply_autostart(true); // 确保注册表项与设置一致（exe 被移动过也能修好）

    if (!g_startHidden) {
        ShowWindow(g_main, SW_SHOW);
        UpdateWindow(g_main);
        if (!hotkey_is_registered()) show_toast(L"全局快捷键 " + hotkey_text() + L" 被其他程序占用，可在设置 → 快捷录入里改一个", 4200);
    } else {
        // 开机自启：只出现桌面挂件与托盘，主窗保持隐藏；顺便压一下工作集
        if (!g_set.showWidget) trim_working_set();
    }

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    tray_remove();
    db_close();
    if (g_brCard) { DeleteObject(g_brCard); g_brCard = nullptr; }
    if (g_brBg) { DeleteObject(g_brBg); g_brBg = nullptr; }
    fonts_free();
    if (g_gdiToken) { Gdiplus::GdiplusShutdown(g_gdiToken); g_gdiToken = 0; }
    CoUninitialize();
    if (g_singleMutex) { ReleaseMutex(g_singleMutex); CloseHandle(g_singleMutex); g_singleMutex = nullptr; }
    return 0;
}
