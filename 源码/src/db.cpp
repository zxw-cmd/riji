// 日迹 · 本地数据层（系统自带 winsqlite3.dll，动态加载，不联网）
#include "app.h"

namespace {
typedef struct sqlite3 sqlite3;
struct SqliteApi {
    HMODULE mod = nullptr;
    int (*open16)(const void*, sqlite3**) = nullptr;
    int (*close)(sqlite3*) = nullptr;
    int (*exec)(sqlite3*, const char*, void*, void*, char**) = nullptr;
    int (*prepare)(sqlite3*, const char*, int, void**, const char**) = nullptr;
    int (*step)(void*) = nullptr;
    int (*finalize)(void*) = nullptr;
    const unsigned char* (*col_text)(void*, int) = nullptr;
    long long (*col_int64)(void*, int) = nullptr;
    int (*changes)(sqlite3*) = nullptr;
    void (*free_fn)(void*) = nullptr;
    const char* (*errmsg)(sqlite3*) = nullptr;
    int (*busy_timeout)(sqlite3*, int) = nullptr;
    long long (*last_insert_rowid)(sqlite3*) = nullptr;
} g_sq;
sqlite3* g_db = nullptr;
} // namespace

static bool exec_u8(const std::string& sql) {
    if (!g_db || !g_sq.exec) return false;
    return g_sq.exec(g_db, sql.c_str(), nullptr, nullptr, nullptr) == 0;
}
static std::string q(const wstring& s) {
    std::string u = w_to_u8(s);
    std::string o; o.reserve(u.size() + 2); o.push_back('\'');
    for (char c : u) { if (c == '\'') o += "''"; else o.push_back(c); }
    o.push_back('\'');
    return o;
}
static std::string qs(long long v) { char b[32]; snprintf(b, 32, "%lld", v); return b; }
static std::string qi(int v) { char b[16]; snprintf(b, 16, "%d", v); return b; }
static wstring col_w(void* st, int idx) {
    const unsigned char* t = g_sq.col_text(st, idx);
    if (!t) return L"";
    return u8_to_w(std::string((const char*)t));
}

bool db_open() {
    if (g_db) return true;
    g_sq.mod = LoadLibraryW(L"winsqlite3.dll");
    if (!g_sq.mod) return false;
    g_sq.open16 = (decltype(g_sq.open16))GetProcAddress(g_sq.mod, "sqlite3_open16");
    g_sq.close = (decltype(g_sq.close))GetProcAddress(g_sq.mod, "sqlite3_close");
    g_sq.exec = (decltype(g_sq.exec))GetProcAddress(g_sq.mod, "sqlite3_exec");
    g_sq.prepare = (decltype(g_sq.prepare))GetProcAddress(g_sq.mod, "sqlite3_prepare_v2");
    g_sq.step = (decltype(g_sq.step))GetProcAddress(g_sq.mod, "sqlite3_step");
    g_sq.finalize = (decltype(g_sq.finalize))GetProcAddress(g_sq.mod, "sqlite3_finalize");
    g_sq.col_text = (decltype(g_sq.col_text))GetProcAddress(g_sq.mod, "sqlite3_column_text");
    g_sq.col_int64 = (decltype(g_sq.col_int64))GetProcAddress(g_sq.mod, "sqlite3_column_int64");
    g_sq.changes = (decltype(g_sq.changes))GetProcAddress(g_sq.mod, "sqlite3_changes");
    g_sq.free_fn = (decltype(g_sq.free_fn))GetProcAddress(g_sq.mod, "sqlite3_free");
    g_sq.errmsg = (decltype(g_sq.errmsg))GetProcAddress(g_sq.mod, "sqlite3_errmsg");
    g_sq.busy_timeout = (decltype(g_sq.busy_timeout))GetProcAddress(g_sq.mod, "sqlite3_busy_timeout");
    g_sq.last_insert_rowid = (decltype(g_sq.last_insert_rowid))GetProcAddress(g_sq.mod, "sqlite3_last_insert_rowid");
    if (!g_sq.open16 || !g_sq.close || !g_sq.exec || !g_sq.prepare || !g_sq.step || !g_sq.finalize || !g_sq.col_text || !g_sq.col_int64) return false;
    CreateDirectoryW(g_dataDir.c_str(), nullptr);
    if (g_sq.open16(g_dbPath.c_str(), &g_db) != 0 || !g_db) { g_db = nullptr; return false; }
    if (g_sq.busy_timeout) g_sq.busy_timeout(g_db, 1500);
    exec_u8("PRAGMA journal_mode=DELETE;");
    exec_u8("PRAGMA synchronous=NORMAL;");
    exec_u8("PRAGMA cache_size=-512;");
    exec_u8("CREATE TABLE IF NOT EXISTS todos("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "text TEXT NOT NULL,"
            "due TEXT NOT NULL,"
            "done INTEGER NOT NULL DEFAULT 0,"
            "completed_date TEXT,"
            "completed_ts INTEGER,"
            "created TEXT NOT NULL,"
            "sort_order INTEGER NOT NULL DEFAULT 0);");
    exec_u8("CREATE TABLE IF NOT EXISTS memos("
            "id INTEGER PRIMARY KEY AUTOINCREMENT,"
            "text TEXT NOT NULL,"
            "pinned INTEGER NOT NULL DEFAULT 0,"
            "created TEXT NOT NULL,"
            "updated TEXT NOT NULL);");
    exec_u8("CREATE TABLE IF NOT EXISTS settings(k TEXT PRIMARY KEY, v TEXT NOT NULL);");
    exec_u8("CREATE INDEX IF NOT EXISTS idx_todos_due ON todos(due);");
    exec_u8("CREATE INDEX IF NOT EXISTS idx_todos_done ON todos(done, completed_date);");
    return true;
}

void db_close() {
    if (g_db && g_sq.close) { g_sq.close(g_db); g_db = nullptr; }
}

void db_load_all() {
    g_todos.clear(); g_memos.clear();
    if (!g_db) return;
    void* st = nullptr;
    if (g_sq.prepare(g_db, "SELECT id,text,due,done,COALESCE(completed_date,''),COALESCE(completed_ts,0),created,COALESCE(sort_order,0) FROM todos ORDER BY id", -1, &st, nullptr) == 0 && st) {
        while (g_sq.step(st) == 100) {
            Todo t;
            t.id = g_sq.col_int64(st, 0);
            t.text = col_w(st, 1);
            t.due = col_w(st, 2);
            t.done = g_sq.col_int64(st, 3) != 0;
            t.completedDate = col_w(st, 4);
            t.completedTs = g_sq.col_int64(st, 5);
            t.created = col_w(st, 6);
            t.sortOrder = (int)g_sq.col_int64(st, 7);
            g_todos.push_back(t);
        }
        g_sq.finalize(st);
    }
    st = nullptr;
    if (g_sq.prepare(g_db, "SELECT id,text,pinned,created,updated FROM memos ORDER BY id", -1, &st, nullptr) == 0 && st) {
        while (g_sq.step(st) == 100) {
            Memo m;
            m.id = g_sq.col_int64(st, 0);
            m.text = col_w(st, 1);
            m.pinned = g_sq.col_int64(st, 2) != 0;
            m.created = col_w(st, 3);
            m.updated = col_w(st, 4);
            g_memos.push_back(m);
        }
        g_sq.finalize(st);
    }
}

void db_load_settings() {
    if (!g_db) return;
    vector<std::pair<wstring, wstring>> kv;
    void* st = nullptr;
    if (g_sq.prepare(g_db, "SELECT k,v FROM settings", -1, &st, nullptr) == 0 && st) {
        while (g_sq.step(st) == 100) kv.push_back({ col_w(st, 0), col_w(st, 1) });
        g_sq.finalize(st);
    }
    auto get = [&](const wchar_t* key, const wstring& def) -> wstring {
        for (const auto& p : kv) if (p.first == key) return p.second;
        return def;
    };
    auto geti = [&](const wchar_t* key, int def) -> int {
        wstring v = get(key, L"");
        if (v.empty()) return def;
        return _wtoi(v.c_str());
    };
    wstring theme = get(L"theme", L"warm");
    if (theme != L"warm" && theme != L"sea" && theme != L"matcha" && theme != L"sakura" && theme != L"ink") theme = L"warm";
    g_set.theme = theme;
    wstring ac = get(L"accent", L"");
    g_set.accent = (ac.size() == 7 && ac[0] == L'#') ? ac : L"";
    wstring mode = get(L"mode", L"system");
    if (mode != L"light" && mode != L"dark" && mode != L"system") mode = L"system";
    g_set.mode = mode;
    g_set.showWidget = geti(L"show_widget", 1) != 0;
    int lvl = geti(L"widget_level", 0); g_set.widgetLevel = (lvl == 1) ? 1 : 0;
    int op = geti(L"widget_opacity", 90); if (op < 40) op = 40; if (op > 100) op = 100; g_set.widgetOpacity = op;
    g_set.widgetX = geti(L"widget_x", -1);
    g_set.widgetY = geti(L"widget_y", -1);
    int ww = geti(L"widget_w", 288); if (ww < 236) ww = 236; if (ww > 560) ww = 560; g_set.widgetW = ww;
    int wh = geti(L"widget_h", 196); if (wh < 140) wh = 140; if (wh > 460) wh = 460; g_set.widgetH = wh;
    g_set.wpCoexist = geti(L"wp_coexist", 1) != 0;
    g_set.wpControl = geti(L"wp_control", 1) != 0;
    g_set.wpPick = geti(L"wp_pick", 0) != 0;
    g_set.autostart = geti(L"autostart", 0) != 0;
    g_set.trayHintShown = geti(L"tray_hint", 0) != 0;
    g_set.wePaused = geti(L"we_paused", 0) != 0;
    int qm = geti(L"hk_mod", 3) & 15;
    int qv = geti(L"hk_vk", 0x20);
    if (qm == 0 || qv < 0x08 || qv > 0xFE) { qm = 3; qv = 0x20; } // 非法值回退到默认 Ctrl+Alt+Space
    g_set.quickMod = qm;
    g_set.quickVk = qv;
}

void save_setting(const wstring& key, const wstring& val) {
    if (!g_db) return;
    exec_u8("INSERT OR REPLACE INTO settings(k,v) VALUES(" + q(key) + "," + q(val) + ");");
}

Todo* find_todo(long long id) {
    for (auto& t : g_todos) if (t.id == id) return &t;
    return nullptr;
}
Memo* find_memo(long long id) {
    for (auto& m : g_memos) if (m.id == id) return &m;
    return nullptr;
}

long long db_add_todo(const wstring& text, const wstring& due) {
    if (!g_db) return 0;
    wstring now = now_string();
    std::string sql = "INSERT INTO todos(text,due,done,created,sort_order) VALUES(" + q(text) + "," + q(due) + ",0," + q(now) + ",COALESCE((SELECT MAX(sort_order)+1 FROM todos),0));";
    if (!exec_u8(sql)) return 0;
    Todo t; t.id = g_sq.last_insert_rowid ? g_sq.last_insert_rowid(g_db) : 0;
    t.text = text; t.due = due; t.done = false; t.created = now; t.sortOrder = 0;
    g_todos.push_back(t);
    return t.id;
}

void db_set_todo_done(long long id, bool done) {
    Todo* t = find_todo(id);
    if (!t) return;
    if (done) {
        t->done = true;
        t->completedDate = today_string();
        t->completedTs = now_ms();
        if (g_db) exec_u8("UPDATE todos SET done=1, completed_date=" + q(t->completedDate) + ", completed_ts=" + qs(t->completedTs) + " WHERE id=" + qs(id) + ";");
    } else {
        t->done = false;
        t->completedDate.clear();
        t->completedTs = 0;
        if (g_db) exec_u8("UPDATE todos SET done=0, completed_date=NULL, completed_ts=NULL WHERE id=" + qs(id) + ";");
    }
}
void db_toggle_todo(long long id) {
    Todo* t = find_todo(id);
    if (t) db_set_todo_done(id, !t->done);
}
void db_update_todo_text(long long id, const wstring& text) {
    Todo* t = find_todo(id);
    if (!t) return;
    t->text = text;
    if (g_db) exec_u8("UPDATE todos SET text=" + q(text) + " WHERE id=" + qs(id) + ";");
}
void db_update_todo_due(long long id, const wstring& due) {
    Todo* t = find_todo(id);
    if (!t) return;
    t->due = due;
    if (g_db) exec_u8("UPDATE todos SET due=" + q(due) + " WHERE id=" + qs(id) + ";");
}
void db_delete_todo(long long id) {
    for (size_t i = 0; i < g_todos.size(); i++) if (g_todos[i].id == id) { g_todos.erase(g_todos.begin() + i); break; }
    if (g_db) exec_u8("DELETE FROM todos WHERE id=" + qs(id) + ";");
}

long long db_add_memo(const wstring& text) {
    if (!g_db) return 0;
    wstring now = now_string();
    if (!exec_u8("INSERT INTO memos(text,pinned,created,updated) VALUES(" + q(text) + ",0," + q(now) + "," + q(now) + ");")) return 0;
    Memo m; m.id = g_sq.last_insert_rowid ? g_sq.last_insert_rowid(g_db) : 0;
    m.text = text; m.pinned = false; m.created = now; m.updated = now;
    g_memos.push_back(m);
    return m.id;
}
void db_update_memo(long long id, const wstring& text) {
    Memo* m = find_memo(id);
    if (!m) return;
    m->text = text; m->updated = now_string();
    if (g_db) exec_u8("UPDATE memos SET text=" + q(text) + ", updated=" + q(m->updated) + " WHERE id=" + qs(id) + ";");
}
void db_set_memo_pin(long long id, bool pinned) {
    Memo* m = find_memo(id);
    if (!m) return;
    m->pinned = pinned;
    if (g_db) exec_u8("UPDATE memos SET pinned=" + qi(pinned ? 1 : 0) + " WHERE id=" + qs(id) + ";");
}
void db_delete_memo(long long id) {
    for (size_t i = 0; i < g_memos.size(); i++) if (g_memos[i].id == id) { g_memos.erase(g_memos.begin() + i); break; }
    if (g_db) exec_u8("DELETE FROM memos WHERE id=" + qs(id) + ";");
}