// 日迹 · 时间、字符串与颜色工具
#include "app.h"

int days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2u) / 5u + (unsigned)d - 1u;
    const unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
    return era * 146097 + (int)doe - 719468;
}

void civil_from_days(int z, int& y, int& m, int& d) {
    z += 719468;
    const int era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    const int yy = (int)yoe + era * 400;
    const unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const unsigned mp = (5u * doy + 2u) / 153u;
    d = (int)(doy - (153u * mp + 2u) / 5u + 1u);
    m = (int)(mp < 10u ? mp + 3u : mp - 9u);
    y = yy + (m <= 2 ? 1 : 0);
}

int today_days() {
    SYSTEMTIME st; GetLocalTime(&st);
    return days_from_civil(st.wYear, st.wMonth, st.wDay);
}

wstring date_from_days(int z) {
    int y, m, d; civil_from_days(z, y, m, d);
    wchar_t buf[32]; swprintf(buf, 32, L"%04d-%02d-%02d", y, m, d);
    return buf;
}

int days_of_date(const wstring& ds) {
    if (ds.size() < 10) return 0;
    int y = _wtoi(ds.substr(0, 4).c_str());
    int m = _wtoi(ds.substr(5, 2).c_str());
    int d = _wtoi(ds.substr(8, 2).c_str());
    return days_from_civil(y, m, d);
}

wstring today_string() { return date_from_days(today_days()); }

wstring now_string() {
    SYSTEMTIME st; GetLocalTime(&st);
    wchar_t buf[32]; swprintf(buf, 32, L"%04d-%02d-%02d %02d:%02d:%02d", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

static int weekday_idx(const wstring& ds) {
    int w = (days_of_date(ds) + 3) % 7;
    return w < 0 ? w + 7 : w;
}
wstring weekday_full(const wstring& ds) {
    static const wchar_t* names[7] = { L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六", L"星期日" };
    return names[weekday_idx(ds)];
}
wstring weekday_short(const wstring& ds) {
    static const wchar_t* names[7] = { L"周一", L"周二", L"周三", L"周四", L"周五", L"周六", L"周日" };
    return names[weekday_idx(ds)];
}
wstring md_text(const wstring& ds) {
    if (ds.size() < 10) return ds;
    int m = _wtoi(ds.substr(5, 2).c_str()), d = _wtoi(ds.substr(8, 2).c_str());
    wchar_t buf[32]; swprintf(buf, 32, L"%d月%d日", m, d);
    return buf;
}
wstring rel_day(const wstring& ds) {
    int n = days_of_date(ds) - today_days();
    if (n == 0) return L"今天";
    if (n == 1) return L"明天";
    if (n == -1) return L"昨天";
    return L"";
}
wstring hm_from_ts(long long ts, bool with_seconds) {
    if (ts <= 0) return L"";
    time_t t = (time_t)(ts / 1000);
    tm lt; localtime_s(&lt, &t);
    wchar_t buf[16];
    if (with_seconds) swprintf(buf, 16, L"%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
    else swprintf(buf, 16, L"%02d:%02d", lt.tm_hour, lt.tm_min);
    return buf;
}
wstring date_from_ts(long long ts) {
    if (ts <= 0) return L"";
    time_t t = (time_t)(ts / 1000);
    tm lt; localtime_s(&lt, &t);
    wchar_t buf[16]; swprintf(buf, 16, L"%04d-%02d-%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday);
    return buf;
}
long long now_ms() {
    FILETIME ft; GetSystemTimeAsFileTime(&ft);
    ULARGE_INTEGER u; u.LowPart = ft.dwLowDateTime; u.HighPart = ft.dwHighDateTime;
    return (long long)((u.QuadPart - 116444736000000000ULL) / 10000ULL);
}

wstring u8_to_w(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], n);
    return out;
}
std::string w_to_u8(const wstring& s) {
    if (s.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &out[0], n, nullptr, nullptr);
    return out;
}
wstring trim_ws(const wstring& s) {
    size_t a = 0, b = s.size();
    auto sp = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n' || c == 0x3000; };
    while (a < b && sp(s[a])) a++;
    while (b > a && sp(s[b - 1])) b--;
    return s.substr(a, b - a);
}

unsigned rgb_from_hex(const wstring& s, unsigned fallback) {
    if (s.size() == 7 && s[0] == L'#') {
        wchar_t* end = nullptr;
        unsigned long v = wcstoul(s.c_str() + 1, &end, 16);
        if (end && *end == 0) return (unsigned)v & 0xFFFFFFu;
    }
    return fallback;
}
wstring hex_from_rgb(unsigned c) {
    wchar_t buf[16]; swprintf(buf, 16, L"#%06X", c & 0xFFFFFFu);
    return buf;
}
static int clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }
unsigned mixc(unsigned a, unsigned b, float t) {
    if (t <= 0.f) return a; if (t >= 1.f) return b;
    int ar = (a >> 16) & 255, ag = (a >> 8) & 255, ab = a & 255;
    int br = (b >> 16) & 255, bg = (b >> 8) & 255, bb = b & 255;
    int r = (int)lround(ar + (br - ar) * t), g = (int)lround(ag + (bg - ag) * t), bl = (int)lround(ab + (bb - ab) * t);
    return ((unsigned)clamp255(r) << 16) | ((unsigned)clamp255(g) << 8) | (unsigned)clamp255(bl);
}
unsigned darken_c(unsigned c, float t) { return mixc(c, 0x000000, t); }
unsigned lighten_c(unsigned c, float t) { return mixc(c, 0xFFFFFF, t); }