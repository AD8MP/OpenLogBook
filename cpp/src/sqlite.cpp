#include "sqlite.h"

static bool is_read_sql(const Str& sql) {
    size_t i = 0;
    while (i < sql.size() && (isspace((unsigned char)sql[i]) || sql[i] == '(')) i++;
    Str w;
    while (i < sql.size() && isalpha((unsigned char)sql[i])) w += (char)toupper((unsigned char)sql[i++]);
    return w == "SELECT" || w == "PRAGMA" || w == "WITH" || w == "VALUES" || w == "EXPLAIN";
}
Stmt::Stmt(Db& db, const Str& sql) : db_(db) {
    if (db.is_remote()) { remote_ = true; sql_ = sql; return; }
    if (sqlite3_prepare_v2(db.handle(), sql.c_str(), -1, &st_, nullptr) != SQLITE_OK)
        throw DbError(db.err() + " [" + sql.substr(0, 200) + "]");
}
Stmt::~Stmt() { if (st_) sqlite3_finalize(st_); }
void Stmt::bind(const Params& p) {
    if (remote_) { p_ = p; return; }
    for (size_t i = 0; i < p.size(); i++) {
        int n = (int)i + 1;
        switch (p[i].k) {
            case Param::Text: sqlite3_bind_text(st_, n, p[i].s.c_str(), (int)p[i].s.size(), SQLITE_TRANSIENT); break;
            case Param::Int: sqlite3_bind_int64(st_, n, p[i].i); break;
            case Param::Real: sqlite3_bind_double(st_, n, p[i].d); break;
            default: sqlite3_bind_null(st_, n);
        }
    }
}
bool Stmt::step() {
    if (remote_) {
        if (!ran_) {
            ran_ = true;
            idx_ = -1;
            if (is_read_sql(sql_)) res_ = db_.remote_call("query", sql_, p_, false);
            else { db_.remote_call("run", sql_, p_); res_ = RemoteResult(); return false; }
        }
        return ++idx_ < (long long)res_.rows.size();
    }
    int r = sqlite3_step(st_);
    if (r == SQLITE_ROW) return true;
    if (r == SQLITE_DONE) return false;
    throw DbError(db_.err());
}
void Stmt::reset() {
    if (remote_) { ran_ = false; idx_ = -1; p_.clear(); return; }
    sqlite3_reset(st_);
    sqlite3_clear_bindings(st_);
}
int Stmt::cols() const { return remote_ ? (int)res_.cols.size() : sqlite3_column_count(st_); }
Str Stmt::name(int i) const {
    if (remote_) return i < (int)res_.cols.size() ? res_.cols[i] : "";
    const char* n = sqlite3_column_name(st_, i); return n ? n : ""; }
Str Stmt::text(int i) const {
    if (remote_) return idx_ >= 0 && idx_ < (long long)res_.rows.size() && i < (int)res_.rows[idx_].size() ? res_.rows[idx_][i] : "";
    const unsigned char* t = sqlite3_column_text(st_, i);
    return t ? Str((const char*)t) : Str();
}
bool Stmt::null(int i) const {
    if (remote_) return idx_ >= 0 && idx_ < (long long)res_.nulls.size() && i < (int)res_.nulls[idx_].size() && res_.nulls[idx_][i];
    return sqlite3_column_type(st_, i) == SQLITE_NULL;
}
Row Stmt::row() const {
    Row r;
    int n = cols();
    for (int i = 0; i < n; i++) r[name(i)] = text(i);
    return r;
}

void Db::open(const Str& p, int timeout_ms) {
    close();
    path = p;
    if (sqlite3_open_v2(p.c_str(), &h_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        Str e = h_ ? sqlite3_errmsg(h_) : "cannot open";
        if (h_) sqlite3_close_v2(h_);
        h_ = nullptr;
        throw DbError("Cannot open " + p + ": " + e);
    }
    sqlite3_busy_timeout(h_, timeout_ms);
}
void Db::close() { if (h_) { sqlite3_close_v2(h_); h_ = nullptr; } }
RemoteResult Db::remote_call(const Str& op, const Str& sql, const Params& p, bool write) {
    std::lock_guard<std::recursive_mutex> g(m_);
    RemoteResult r = remote_->call(op, sql, p);
    if (r.offline) {
        if (write) throw DbOffline("The server computer cannot be reached, so this change was not made. "
                                 "Network > Status shows the connection.");
        r = RemoteResult();   // reads come back empty until the server is back
        r.ok = r.offline = true;
        return r;
    }
    if (!r.ok) throw DbError(r.error.empty() ? Str("the server did not answer") : r.error);
    if (op == "run") { r_last_ = r.last_id; r_changes_ = r.changes; }
    return r;
}
void Db::exec(const Str& sql) {
    std::lock_guard<std::recursive_mutex> g(m_);
    if (remote_) { remote_call("exec", sql); return; }
    char* e = nullptr;
    if (sqlite3_exec(h_, sql.c_str(), nullptr, nullptr, &e) != SQLITE_OK) {
        Str msg = e ? e : "SQL error";
        if (e) sqlite3_free(e);
        throw DbError(msg);
    }
}
void Db::run(const Str& sql, const Params& p) {
    std::lock_guard<std::recursive_mutex> g(m_);
    Stmt s(*this, sql);
    s.bind(p);
    while (s.step()) {}
}
std::vector<Row> Db::query(const Str& sql, const Params& p) {
    std::lock_guard<std::recursive_mutex> g(m_);
    Stmt s(*this, sql);
    s.bind(p);
    std::vector<Row> out;
    while (s.step()) out.push_back(s.row());
    return out;
}
std::optional<Row> Db::one(const Str& sql, const Params& p) {
    std::lock_guard<std::recursive_mutex> g(m_);
    Stmt s(*this, sql);
    s.bind(p);
    if (s.step()) return s.row();
    return std::nullopt;
}
Str Db::scalar(const Str& sql, const Params& p, const Str& def) {
    std::lock_guard<std::recursive_mutex> g(m_);
    Stmt s(*this, sql);
    s.bind(p);
    if (s.step() && !s.null(0)) return s.text(0);
    return def;
}
long long Db::last_id() { return remote_ ? r_last_ : sqlite3_last_insert_rowid(h_); }
int Db::changes() { return remote_ ? r_changes_ : sqlite3_changes(h_); }
Str Db::err() { return remote_ ? Str("backups are made on the server computer") : h_ ? sqlite3_errmsg(h_) : "database not open"; }
bool Db::backup_to(const Str& dest) {
    std::lock_guard<std::recursive_mutex> g(m_);
    if (remote_) return false;
    sqlite3* d = nullptr;
    if (sqlite3_open_v2(dest.c_str(), &d, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        if (d) sqlite3_close_v2(d);
        return false;
    }
    sqlite3_backup* b = sqlite3_backup_init(d, "main", h_, "main");
    bool ok = false;
    if (b) {
        sqlite3_backup_step(b, -1);
        ok = sqlite3_backup_finish(b) == SQLITE_OK;
    }
    sqlite3_close_v2(d);
    return ok;
}
Str sql_quote_ident(const Str& name) { return "\"" + u::replace_all(name, "\"", "\"\"") + "\""; }
