// Thin RAII wrapper over SQLite. All values travel as UTF-8 text (the log stores TEXT columns).
#pragma once
#include "util.h"
#include <mutex>
#include <stdexcept>
#if __has_include("../third_party/sqlite3.h")
#include "../third_party/sqlite3.h"
#else
#include "sqlite_min.h"
#endif

struct DbError : std::runtime_error { using std::runtime_error::runtime_error; };
struct DbOffline : DbError { using DbError::DbError; };   // remote log: the server cannot be reached

// A bound parameter: text, integer, real or NULL.
struct Param {
    enum K { Text, Int, Real, Nul } k = Nul;
    Str s; long long i = 0; double d = 0;
    Param() {}
    Param(const Str& v) : k(Text), s(v) {}
    Param(const char* v) : k(Text), s(v) {}
    Param(int v) : k(Int), i(v) {}
    Param(long long v) : k(Int), i(v) {}
    Param(double v) : k(Real), d(v) {}
};
using Params = std::vector<Param>;

// A Db can also stand for a log on another computer (Network > Client): every statement goes there (lan.cpp).
struct RemoteResult {
    bool ok = false, offline = false;   // offline: the server could not be reached
    Str error;
    StrVec cols;
    std::vector<StrVec> rows;
    std::vector<std::vector<char>> nulls;
    long long last_id = 0;
    int changes = 0;
};
class DbRemote {
public:
    virtual ~DbRemote() {}
    // op: "query" (rows back), "run" (one statement), "exec" (one or more, no params), or a note such as "logged"
    virtual RemoteResult call(const Str& op, const Str& sql, const Params& p) = 0;
};

class Db;
class Stmt {
public:
    Stmt(Db& db, const Str& sql);
    ~Stmt();
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;
    void bind(const Params& p);
    bool step();                 // true = row available
    void reset();
    int cols() const;
    Str name(int i) const;
    Str text(int i) const;
    bool null(int i) const;
    Row row() const;             // column name -> text ('' for NULL)
private:
    Db& db_;
    sqlite3_stmt* st_ = nullptr;
    // remote
    bool remote_ = false, ran_ = false;
    Str sql_;
    Params p_;
    RemoteResult res_;
    long long idx_ = -1;
};

class Db {
public:
    Db() {}
    explicit Db(const Str& path, int timeout_ms = 30000) { open(path, timeout_ms); }
    ~Db() { close(); }
    Db(const Db&) = delete;
    Db& operator=(const Db&) = delete;
    void open(const Str& path, int timeout_ms = 30000);
    void close();
    bool is_open() const { return h_ != nullptr || remote_; }
    void set_remote(std::shared_ptr<DbRemote> r) { close(); remote_ = std::move(r); }
    bool is_remote() const { return (bool)remote_; }
    RemoteResult remote_call(const Str& op, const Str& sql, const Params& p = {}, bool write = true);
    void exec(const Str& sql);                                   // one or more statements, no params
    void run(const Str& sql, const Params& p = {});              // one statement with params
    std::vector<Row> query(const Str& sql, const Params& p = {});
    std::optional<Row> one(const Str& sql, const Params& p = {});
    Str scalar(const Str& sql, const Params& p = {}, const Str& def = "");
    long long last_id();
    int changes();
    Str err();
    sqlite3* handle() { return h_; }
    std::recursive_mutex& mtx() { return m_; }
    bool backup_to(const Str& dest_path);                        // online backup API
    Str path;
private:
    sqlite3* h_ = nullptr;
    std::recursive_mutex m_;
    std::shared_ptr<DbRemote> remote_;
    long long r_last_ = 0;
    int r_changes_ = 0;
};

// Transaction guard: BEGIN on construction, ROLLBACK unless commit() was called.
struct Tx {
    Db& db; bool done = false;
    explicit Tx(Db& d) : db(d) { db.mtx().lock(); db.exec("BEGIN"); }
    void commit() { if (!done) { db.exec("COMMIT"); done = true; } }
    ~Tx() { if (!done) { try { db.exec("ROLLBACK"); } catch (...) {} } db.mtx().unlock(); }
};

Str sql_quote_ident(const Str& name);   // "name"
