// 日迹 · Wallpaper Engine 联动（探测路径 / 官方命令行控制 / 从屏幕取色）
#include "app.h"
#include <tlhelp32.h>

static bool file_exists(const wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

wstring we_detect_path(bool* running) {
    if (running) *running = false;
    // 1) 优先从正在运行的进程取安装路径
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap && snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe = {}; pe.dwSize = sizeof(pe);
        wstring found32, found64;
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"wallpaper32.exe") == 0 || _wcsicmp(pe.szExeFile, L"wallpaper64.exe") == 0) {
                    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pe.th32ProcessID);
                    if (hp) {
                        wchar_t buf[MAX_PATH * 2]; DWORD n = (DWORD)(sizeof(buf) / sizeof(buf[0]));
                        if (QueryFullProcessImageNameW(hp, 0, buf, &n)) {
                            if (_wcsicmp(pe.szExeFile, L"wallpaper32.exe") == 0) found32 = buf; else found64 = buf;
                        }
                        CloseHandle(hp);
                    }
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        if (!found32.empty() || !found64.empty()) {
            if (running) *running = true;
            if (!found32.empty()) return found32;
            // 同目录下若有 wallpaper32.exe 优先用它（CLI 文档推荐）
            size_t pos = found64.find_last_of(L"\\/");
            if (pos != wstring::npos) {
                wstring alt = found64.substr(0, pos + 1) + L"wallpaper32.exe";
                if (file_exists(alt)) return alt;
            }
            return found64;
        }
    }
    // 2) 注册表：Steam 安装位置
    vector<wstring> roots;
    HKEY k = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_QUERY_VALUE, &k) == ERROR_SUCCESS) {
        wchar_t buf[MAX_PATH * 2]; DWORD sz = sizeof(buf), type = 0;
        if (RegQueryValueExW(k, L"SteamPath", nullptr, &type, (LPBYTE)buf, &sz) == ERROR_SUCCESS) {
            wstring s = buf;
            for (auto& c : s) if (c == L'/') c = L'\\';
            roots.push_back(s);
        }
        RegCloseKey(k);
    }
    wchar_t pf[MAX_PATH * 2] = {};
    if (GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH * 2)) roots.push_back(wstring(pf) + L"\\Steam");
    if (GetEnvironmentVariableW(L"ProgramFiles", pf, MAX_PATH * 2)) roots.push_back(wstring(pf) + L"\\Steam");
    for (const auto& r : roots) {
        wstring base = r + L"\\steamapps\\common\\wallpaper_engine\\";
        if (file_exists(base + L"wallpaper32.exe")) return base + L"wallpaper32.exe";
        if (file_exists(base + L"wallpaper64.exe")) return base + L"wallpaper64.exe";
    }
    return L"";
}

bool we_is_running() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    bool found = false;
    if (snap && snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe = {}; pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, L"wallpaper32.exe") == 0 || _wcsicmp(pe.szExeFile, L"wallpaper64.exe") == 0) { found = true; break; }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    return found;
}

bool we_control(const wchar_t* cmd) {
    wstring exe = we_detect_path();
    if (exe.empty()) return false;
    wstring args = wstring(L"-control ") + cmd;
    wstring dir = exe.substr(0, exe.find_last_of(L"\\/"));
    HINSTANCE r = ShellExecuteW(nullptr, L"open", exe.c_str(), args.c_str(), dir.c_str(), SW_HIDE);
    return (INT_PTR)r > 32;
}

static void rgb2hsl(float r, float g, float b, float& h, float& s, float& l) {
    float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
    l = (mx + mn) * 0.5f;
    float d = mx - mn;
    if (d < 1e-5f) { h = 0; s = 0; return; }
    s = l > 0.5f ? d / (2.f - mx - mn) : d / (mx + mn);
    if (mx == r) h = fmodf((g - b) / d + 6.f, 6.f);
    else if (mx == g) h = (b - r) / d + 2.f;
    else h = (r - g) / d + 4.f;
    h *= 60.f;
}
static unsigned hsl2rgb(float h, float s, float l) {
    float c = (1.f - fabsf(2.f * l - 1.f)) * s;
    float hp = fmodf(h, 360.f) / 60.f;
    float x = c * (1.f - fabsf(fmodf(hp, 2.f) - 1.f));
    float r = 0, g = 0, b = 0;
    if (hp < 1) { r = c; g = x; }
    else if (hp < 2) { r = x; g = c; }
    else if (hp < 3) { g = c; b = x; }
    else if (hp < 4) { g = x; b = c; }
    else if (hp < 5) { r = x; b = c; }
    else { r = c; b = x; }
    float m = l - c * 0.5f;
    auto cv = [&](float v) { int n = (int)lround((v + m) * 255.f); return n < 0 ? 0 : (n > 255 ? 255 : n); };
    return ((unsigned)cv(r) << 16) | ((unsigned)cv(g) << 8) | (unsigned)cv(b);
}

bool we_shot_pick_accent(unsigned& rgbOut) {
    RECT wa; SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int sw = wa.right - wa.left, sh = wa.bottom - wa.top;
    if (sw < 100 || sh < 100) return false;
    const int TW = 128, TH = 80;
    HDC screen = GetDC(nullptr);
    if (!screen) return false;
    HDC mem = CreateCompatibleDC(screen);
    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth = TW; bi.bmiHeader.biHeight = -TH;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mem, bmp);
        SetStretchBltMode(mem, HALFTONE);
        SetBrushOrgEx(mem, 0, 0, nullptr);
        BOOL blt = StretchBlt(mem, 0, 0, TW, TH, screen, wa.left, wa.top, sw, sh, SRCCOPY);
        SelectObject(mem, old);
        if (blt) {
            const unsigned char* px = (const unsigned char*)bits;
            struct Bin { double w = 0, r = 0, g = 0, b = 0; } bins[12];
            double tw = 0, tr = 0, tg = 0, tb = 0;
            for (int i = 0; i < TW * TH; i++) {
                float r = px[i * 4 + 2] / 255.f, g = px[i * 4 + 1] / 255.f, b = px[i * 4 + 0] / 255.f;
                tr += r; tg += g; tb += b;
                float mx = std::max(r, std::max(g, b)), mn = std::min(r, std::min(g, b));
                float l = (mx + mn) * 0.5f, d = mx - mn;
                if (mx < 0.18f || d < 0.04f) continue;
                float s = l > 0.5f ? d / (2.f - mx - mn) : d / (mx + mn);
                if (s < 0.16f) continue;
                float h = 0, ss = 0, ll = 0; rgb2hsl(r, g, b, h, ss, ll);
                int bin = ((int)(h / 30.f)) % 12; if (bin < 0) bin += 12;
                double w = (double)(s * s) * (0.35 + 0.65 * std::min(1.f, mx / 0.72f));
                bins[bin].w += w; bins[bin].r += w * r; bins[bin].g += w * g; bins[bin].b += w * b; tw += w;
            }
            float h = 0, s = 0, l = 0;
            if (tw > 0.0001) {
                int best = 0; double bw = -1;
                for (int i = 0; i < 12; i++) {
                    // 与相邻色相桶做一点平滑，避免临界色相来回跳
                    double wsum = bins[i].w * 2.0 + bins[(i + 11) % 12].w + bins[(i + 1) % 12].w;
                    if (wsum > bw) { bw = wsum; best = i; }
                }
                double ww = bins[best].w + bins[(best + 11) % 12].w * 0.5 + bins[(best + 1) % 12].w * 0.5;
                double rr = bins[best].r + bins[(best + 11) % 12].r * 0.5 + bins[(best + 1) % 12].r * 0.5;
                double gg = bins[best].g + bins[(best + 11) % 12].g * 0.5 + bins[(best + 1) % 12].g * 0.5;
                double bb = bins[best].b + bins[(best + 11) % 12].b * 0.5 + bins[(best + 1) % 12].b * 0.5;
                if (ww < 1e-6) { ww = bins[best].w; rr = bins[best].r; gg = bins[best].g; bb = bins[best].b; }
                rgb2hsl((float)(rr / ww), (float)(gg / ww), (float)(bb / ww), h, s, l);
            } else {
                float n = (float)(TW * TH);
                rgb2hsl((float)(tr / n), (float)(tg / n), (float)(tb / n), h, s, l);
            }
            if (s < 0.42f) s = 0.42f; if (s > 0.72f) s = 0.72f;
            if (l < 0.44f) l = 0.44f; if (l > 0.56f) l = 0.56f;
            rgbOut = hsl2rgb(h, s, l);
            ok = true;
        }
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}
