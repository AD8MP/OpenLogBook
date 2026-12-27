#include "database.h"
#include "bands.h"
#include <windows.h>
#include <algorithm>
#include <regex>

const StrVec& QSO_COLUMNS() {
    static StrVec v = [] { StrVec r; for (auto& f : QSO_FIELDS) r.push_back(f.col); return r; }();
    return v;
}
const std::set<Str>& NONSTANDARD_COLUMNS() {
    static std::set<Str> s = [] { std::set<Str> r; for (auto& f : QSO_FIELDS) if (Str(f.group) == "Other" || u::starts(f.col, "n3fjp_")) r.insert(f.col); return r; }();
    return s;
}
bool is_qso_column(const Str& col) {
    static std::set<Str> s(QSO_COLUMNS().begin(), QSO_COLUMNS().end());
    return s.count(col) > 0;
}

// ---------- ConfigDB ----------
ConfigDB::ConfigDB(const Str& p) : path(p) {
    db_.open(p);
    db_.exec("CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT)");
}
bool ConfigDB::is_empty() { return db_.scalar("SELECT COUNT(*) FROM settings") == "0"; }
Settings ConfigDB::all() {
    Settings s;
    for (auto& r : db_.query("SELECT key, value FROM settings")) s[r["key"]] = r["value"];
    return s;
}
void ConfigDB::set(const Settings& values) {
    Tx tx(db_);
    Stmt st(db_, "INSERT OR REPLACE INTO settings(key, value) VALUES (?, ?)");
    for (auto& kv : values) { st.bind({kv.first, kv.second}); st.step(); st.reset(); }
    tx.commit();
}

// ---------- LogDB ----------
LogDB::LogDB(const Str& p, const Str& config_path) {
    path = p.empty() ? u::path_join(u::data_dir(), "log.db") : p;
    conn.open(path);
    conn.exec("PRAGMA journal_mode=WAL");
    init();
    cfg = std::make_unique<ConfigDB>(config_path.empty() ? u::path_join(u::dirname(path), "config.db") : config_path);
    migrate_settings();
}
LogDB::LogDB(std::function<std::shared_ptr<DbRemote>()> make_link, const Str& config_path) : make_link_(std::move(make_link)) {
    path = "";
    conn.set_remote(make_link_());
    cfg = std::make_unique<ConfigDB>(config_path);
}
std::unique_ptr<Db> LogDB::new_connection() {
    if (make_link_) {
        auto d = std::make_unique<Db>();
        d->set_remote(make_link_());
        return d;
    }
    auto d = std::make_unique<Db>(path);
    d->exec("PRAGMA journal_mode=WAL");
    return d;
}
void LogDB::migrate_settings() {
    // Older versions kept settings inside log.db: move them to config.db once.
    if (!conn.one("SELECT name FROM sqlite_master WHERE type='table' AND name='settings'")) return;
    auto rows = conn.query("SELECT key, value FROM settings");
    if (!rows.empty() && cfg->is_empty()) {
        Settings s;
        for (auto& r : rows) s[r["key"]] = r["value"];
        cfg->set(s);
    }
    conn.exec("DROP TABLE IF EXISTS settings_moved_to_config_db");
    conn.exec("ALTER TABLE settings RENAME TO settings_moved_to_config_db");
}
void LogDB::init() {
    StrVec cols;
    for (auto& c : QSO_COLUMNS()) cols.push_back(sql_quote_ident(c) + " TEXT DEFAULT ''");
    conn.exec("CREATE TABLE IF NOT EXISTS qso (\n id INTEGER PRIMARY KEY AUTOINCREMENT,\n " + u::join(cols, ",\n ") +
              ",\n created TEXT DEFAULT '',\n updated TEXT DEFAULT ''\n);\n"
              "CREATE INDEX IF NOT EXISTS idx_qso_call ON qso(call);\n"
              "CREATE INDEX IF NOT EXISTS idx_qso_date ON qso(qso_date, time_on);\n"
              "CREATE INDEX IF NOT EXISTS idx_qso_dxcc ON qso(dxcc, band, mode, submode);");   // new country / band / mode
    std::set<Str> existing;
    for (auto& r : conn.query("PRAGMA table_info(qso)")) existing.insert(r["name"]);
    for (auto& c : QSO_COLUMNS())
        if (!existing.count(c)) conn.exec("ALTER TABLE qso ADD COLUMN " + sql_quote_ident(c) + " TEXT DEFAULT ''");
    drop_sig_columns(existing);
}
// Up to 1.61 a park was kept three times: POTA Ref, SIG and SIG Info. Now once, and SIG is written when a log is exported.
void LogDB::drop_sig_columns(const std::set<Str>& existing) {
    const char* sides[2][4] = {{"sig", "sig_info", "pota_ref", "wwff_ref"}, {"my_sig", "my_sig_info", "my_pota_ref", "my_wwff_ref"}};
    for (auto& s : sides) if (!existing.count(s[0]) || !existing.count(s[1])) return;
    try {
        auto t = [](const char* c) { return Str("TRIM(COALESCE(") + c + ",''))"; };
        StrVec any, other;
        for (auto& s : sides) {
            any.push_back(t(s[0]) + "<>'' OR " + t(s[1]) + "<>''");
            other.push_back("(" + any.back() + ") AND UPPER(" + t(s[0]) + ") NOT IN ('POTA','WWFF')");
        }
        const bool used = conn.scalar("SELECT COUNT(*) FROM qso WHERE " + u::join(any, " OR ")) != "0";
        const bool keep = conn.scalar("SELECT COUNT(*) FROM qso WHERE (" + u::join(other, ") OR (") + ")") != "0";
        if (used && !keep && !backup(u::path_join(u::dirname(path), "log_before_sig_" + u::utc_str("%Y%m%d_%H%M%S") + ".db"))) return;
        Tx tx(conn);
        for (auto& s : sides)
            for (int k : {2, 3})
                conn.exec(Str("UPDATE qso SET ") + s[k] + "=UPPER(" + t(s[1]) + ") WHERE UPPER(" + t(s[0]) + ")='" + (k == 2 ? "POTA" : "WWFF") +
                          "' AND " + t(s[k]) + "='' AND " + t(s[1]) + "<>''");
        if (!keep)   // another program's values stay where they are
            for (auto& s : sides) for (int k : {0, 1}) conn.exec(Str("ALTER TABLE qso DROP COLUMN ") + s[k]);
        tx.commit();
    } catch (std::exception&) {}   // the log is in use, or the like: next time
}
Settings LogDB::get_settings() {
    Settings s;
    for (auto& kv : DEFAULT_SETTINGS) s[kv.first] = kv.second;
    for (auto& kv : cfg->all()) s[kv.first] = kv.second;
    return s;
}
void LogDB::set_settings(const Settings& values) { cfg->set(values); }

Row LogDB::clean(const Row& qso) {
    Row out;
    for (auto& c : QSO_COLUMNS()) {
        auto it = qso.find(c);
        if (it != qso.end()) out[c] = u::trim(it->second);
    }
    if (out.count("call")) out["call"] = u::upper(out["call"]);
    return out;
}
long long LogDB::add_qso(const Row& qso, Db* c) {
    Db& d = c ? *c : conn;
    Row q = clean(qso);
    Str now = u::utc_str("%Y-%m-%d %H:%M:%S");
    q["created"] = q["updated"] = now;
    StrVec keys, marks; Params p;
    for (auto& kv : q) { keys.push_back(sql_quote_ident(kv.first)); marks.push_back("?"); p.push_back(kv.second); }
    std::lock_guard<std::recursive_mutex> g(d.mtx());
    try {
        d.run("INSERT INTO qso (" + u::join(keys, ",") + ") VALUES (" + u::join(marks, ",") + ")", p);
    } catch (DbOffline&) {
        if (!keep_offline) throw;
        keep_offline(q);
        return 0;
    }
    return d.last_id();
}
void LogDB::update_qso(long long id, const Row& qso, Db* c) {
    Db& d = c ? *c : conn;
    Row q = clean(qso);
    q["updated"] = u::utc_str("%Y-%m-%d %H:%M:%S");
    StrVec sets; Params p;
    for (auto& kv : q) { sets.push_back(sql_quote_ident(kv.first) + "=?"); p.push_back(kv.second); }
    p.push_back(id);
    d.run("UPDATE qso SET " + u::join(sets, ",") + " WHERE id=?", p);
}
void LogDB::delete_qsos(const std::vector<long long>& ids) {
    Tx tx(conn);
    Stmt st(conn, "DELETE FROM qso WHERE id=?");
    for (auto id : ids) { st.bind({id}); st.step(); st.reset(); }
    tx.commit();
}
std::optional<Row> LogDB::get_qso(long long id) { return conn.one("SELECT * FROM qso WHERE id=?", {id}); }
Str next_day(const Str& d) {
    u::DT x;
    x.year = std::stoi(d.substr(0, 4)); x.mon = std::stoi(d.substr(4, 2)); x.day = std::stoi(d.substr(6, 2));
    return u::strftime_dt(u::from_epoch(u::to_epoch(x) + 86400), "%Y%m%d");
}
Str local_midnight_utc(const Str& d) {
    SYSTEMTIME l{}, z{};
    l.wYear = (WORD)std::stoi(d.substr(0, 4)); l.wMonth = (WORD)std::stoi(d.substr(4, 2)); l.wDay = (WORD)std::stoi(d.substr(6, 2));
    // the rules of that year (the USA changed its dates in 2007); without them, today's
    using Fn = BOOL(WINAPI*)(const DYNAMIC_TIME_ZONE_INFORMATION*, const SYSTEMTIME*, LPSYSTEMTIME);
    static const Fn ex = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "TzSpecificLocalTimeToSystemTimeEx");
    if (!(ex && ex(nullptr, &l, &z)) && !TzSpecificLocalTimeToSystemTime(nullptr, &l, &z)) return d + "000000";
    return u::fmt("%04d%02d%02d%02d%02d%02d", z.wYear, z.wMonth, z.wDay, z.wHour, z.wMinute, z.wSecond);
}
std::optional<DateSearch> date_search(const Str& typed) {
#define ONE_DATE R"((\d{8}|\d{4}[-/.]\d{1,2}[-/.]\d{1,2}|\d{1,2}[-/.]\d{1,2}[-/.]\d{4})\s*([lz]?))"
    static const std::regex re("^\\s*" ONE_DATE "(?:\\s*-\\s*(?:" ONE_DATE ")?)?\\s*$", std::regex::icase);
#undef ONE_DATE
    std::smatch m;
    if (!std::regex_match(typed, m, re)) return std::nullopt;
    Str a = parse_date(m[1].str()), b = m[3].matched ? parse_date(m[3].str()) : a, zone = u::lower(m[4].length() ? m[4].str() : m[2].str());
    if (a.empty() || b.empty()) return std::nullopt;   // no such day: looked for as text
    if (a > b) std::swap(a, b);
    DateSearch s;
    if (zone == "l") {
        const Str at = "qso_date || substr(COALESCE(time_on,'') || '000000', 1, 6)";
        s.where = at + " >= ? AND " + at + " < ?";
        s.params = {local_midnight_utc(a), local_midnight_utc(next_day(b))};
    } else {
        s.where = "qso_date BETWEEN ? AND ?";
        s.params = {a, b};
    }
    s.text = fmt_date(a) + (a == b ? Str() : " - " + fmt_date(b)) + (zone == "l" ? " local" : " UTC");
    return s;
}
std::vector<Row> LogDB::search(const Str& text, int limit, const Str& where_extra, const Params& extra, const Str& columns) {
    Str sql = "SELECT " + columns + " FROM qso";
    Params p;
    StrVec clauses;
    Str t = u::trim(text);
    static const StrVec in = {"call", "name", "qth", "state", "country", "gridsquare", "comment", "notes", "band", "mode", "submode",
                              "pota_ref", "sota_ref", "qso_date", "my_pota_ref", "my_sota_ref"};
    // SQL finds the candidates (it may run on another computer's server); whole words are sorted out here
    const bool wild = u::has_wildcards(t);
    if (wild && columns != "*") sql = "SELECT " + columns + ", " + u::join(in, ", ") + " FROM qso";
    if (!t.empty()) {
        StrVec any;
        for (auto& c : in) { any.push_back(c + " LIKE ? ESCAPE '\\'"); p.push_back(u::like_pattern(t)); }
        clauses.push_back("(" + u::join(any, " OR ") + ")");
    }
    if (!where_extra.empty()) {
        clauses.push_back(where_extra);
        p.insert(p.end(), extra.begin(), extra.end());
    }
    if (!clauses.empty()) sql += " WHERE " + u::join(clauses, " AND ");
    sql += " ORDER BY qso_date DESC, time_on DESC, id DESC";
    if (limit > 0 && !wild) sql += " LIMIT " + std::to_string(limit);
    auto rows = conn.query(sql, p);
    if (wild) {
        rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const Row& r) {
            return std::none_of(in.begin(), in.end(), [&](const Str& c) { return u::matches(u::get(r, c), t); });
        }), rows.end());
        if (limit > 0 && rows.size() > (size_t)limit) rows.resize(limit);
    }
    return rows;
}
std::vector<Row> LogDB::previous_qsos(const Str& call) {
    return conn.query("SELECT * FROM qso WHERE call=? ORDER BY qso_date DESC, time_on DESC", {u::upper(call)});
}
long long LogDB::count() { return std::stoll(conn.scalar("SELECT COUNT(*) FROM qso", {}, "0")); }
WorkedStatus LogDB::worked_status(const Str& dxcc, const Str& band, const Str& mode) {
    WorkedStatus r;
    if (dxcc.empty()) return r;
    // answered from the index, instead of every contact with that country coming back here
    auto n = conn.one("SELECT EXISTS(SELECT 1 FROM qso WHERE dxcc=?) AS n, EXISTS(SELECT 1 FROM qso WHERE dxcc=? AND band=?) AS b, "
                      "EXISTS(SELECT 1 FROM qso WHERE dxcc=? AND (mode=? OR submode=?)) AS m", {dxcc, dxcc, band, dxcc, mode, mode});
    auto num = [&](const char* k) { return n ? u::to_int(u::get(*n, k)).value_or(0) : 0; };
    if (!num("n")) { r.new_dxcc = true; return r; }
    r.new_band = !band.empty() && !num("b");
    r.new_mode = !mode.empty() && !num("m");
    return r;
}

// ---------- CallbookDB ----------
CallbookDB::CallbookDB(const Str& p) {
    path = p.empty() ? u::path_join(u::data_dir(), "callbook.db") : p;
    auto c = connect();
    c->exec(R"(
        CREATE TABLE IF NOT EXISTS callbook (
            call TEXT PRIMARY KEY, name TEXT, first TEXT, last TEXT, addr1 TEXT,
            city TEXT, state TEXT, zip TEXT, country TEXT, license_class TEXT,
            grant_date TEXT, expires TEXT, frn TEXT, source TEXT
        );
        CREATE TABLE IF NOT EXISTS cty_entity (
            prefix TEXT PRIMARY KEY, name TEXT, dxcc TEXT, cont TEXT, cqz TEXT,
            ituz TEXT, lat REAL, lon REAL, gmt REAL
        );
        CREATE TABLE IF NOT EXISTS cty_prefix (
            prefix TEXT, exact INTEGER, entity TEXT, cqz TEXT, ituz TEXT, cont TEXT,
            PRIMARY KEY (prefix, exact)
        );
        CREATE TABLE IF NOT EXISTS meta (key TEXT PRIMARY KEY, value TEXT);
    )");
}
std::unique_ptr<Db> CallbookDB::connect() {
    auto d = std::make_unique<Db>(path, 60000);
    d->exec("PRAGMA journal_mode=WAL");
    return d;
}
Settings CallbookDB::get_meta(Db* c) {
    std::unique_ptr<Db> own;
    if (!c) { own = connect(); c = own.get(); }
    Settings m;
    for (auto& r : c->query("SELECT key, value FROM meta")) m[r["key"]] = r["value"];
    return m;
}
