#include "undo.h"

namespace undo {
namespace {
const int KEEP_STEPS = 50;              // per scope
const long long KEEP_ROWS = 200000;     // all steps together: the oldest go first

void ensure(Db& store) {
    store.exec("CREATE TABLE IF NOT EXISTS undo (n INTEGER PRIMARY KEY AUTOINCREMENT, scope TEXT, at TEXT, label TEXT, "
               "kind TEXT, nrows INTEGER, rows TEXT)");
}
void prune(Db& store, const Str& scope) {
    store.run("DELETE FROM undo WHERE scope=? AND n NOT IN (SELECT n FROM undo WHERE scope=? ORDER BY n DESC LIMIT ?)",
              {scope, scope, KEEP_STEPS});
    for (;;) {
        long long total = u::to_int(store.scalar("SELECT COALESCE(SUM(nrows),0) FROM undo", {}, "0")).value_or(0);
        long long steps = u::to_int(store.scalar("SELECT COUNT(*) FROM undo", {}, "0")).value_or(0);
        if (total <= KEEP_ROWS || steps <= 1) break;
        store.run("DELETE FROM undo WHERE n=(SELECT MIN(n) FROM undo)");
    }
}
}  // namespace

void save_rows(Db& store, const Str& scope, const Str& label, const std::vector<Row>& rows, bool deleting) {
    if (rows.empty()) return;
    ensure(store);
    Json arr = Json::array();
    for (auto& r : rows) {
        Json o = Json::object();
        for (auto& [k, v] : r) if (!v.empty()) o[k] = v;   // empty columns are put back empty anyway
        arr.push(o);
    }
    store.run("INSERT INTO undo (scope, at, label, kind, nrows, rows) VALUES (?,?,?,?,?,?)",
              {scope, u::utc_str("%Y-%m-%d %H:%M:%S"), label, Str(deleting ? "delete" : "edit"), (long long)rows.size(), arr.dump()});
    prune(store, scope);
}

void save(Db& store, LogDB& log, const Str& scope, const Str& label, const std::vector<long long>& ids, bool deleting) {
    std::vector<Row> rows;
    rows.reserve(ids.size());
    for (size_t i = 0; i < ids.size(); i += 500) {   // in blocks: one query per 500 contacts
        StrVec marks;
        Params p;
        for (size_t k = i; k < ids.size() && k < i + 500; k++) { marks.push_back("?"); p.push_back(ids[k]); }
        for (auto& r : log.conn.query("SELECT * FROM qso WHERE id IN (" + u::join(marks, ",") + ")", p)) rows.push_back(std::move(r));
    }
    save_rows(store, scope, label, rows, deleting);
}

Str last(Db& store, const Str& scope) {
    ensure(store);
    return store.scalar("SELECT label FROM undo WHERE scope=? ORDER BY n DESC LIMIT 1", {scope});
}

Str undo_last(Db& store, LogDB& log, const Str& scope, std::vector<long long>* ids) {
    ensure(store);
    auto step = store.one("SELECT n, label, kind, rows FROM undo WHERE scope=? ORDER BY n DESC LIMIT 1", {scope});
    if (!step) return "";
    bool ok = true;
    Json arr = Json::parse((*step)["rows"], &ok);
    if (!ok || arr.t != Json::Array) throw DbError("The undo information is damaged.");
    static const StrVec extra = {"created", "updated"};
    StrVec cols = QSO_COLUMNS();
    cols.insert(cols.end(), extra.begin(), extra.end());
    Str sets, names, marks;
    for (auto& c : cols) {
        sets += (sets.empty() ? "" : ",") + sql_quote_ident(c) + "=?";
        names += "," + sql_quote_ident(c);
        marks += ",?";
    }
    {
        Tx tx(log.conn);
        for (auto& o : arr.a) {
            long long id = u::to_int(o["id"].str()).value_or(0);
            Params p;
            for (auto& c : cols) p.push_back(o[c].str());
            bool exists = id && log.conn.one("SELECT id FROM qso WHERE id=?", {id});
            if (exists) {   // an edit: every column back as it was
                p.push_back(id);
                log.conn.run("UPDATE qso SET " + sets + " WHERE id=?", p);
            } else {        // a delete (or a contact deleted since): add it again, with its old number if free
                p.insert(p.begin(), id ? Param(id) : Param());
                log.conn.run("INSERT INTO qso (id" + names + ") VALUES (?" + marks + ")", p);
                if (!id) id = log.conn.last_id();
            }
            if (ids) ids->push_back(id);
        }
        tx.commit();
    }
    store.run("DELETE FROM undo WHERE n=?", {u::to_int((*step)["n"]).value_or(0)});
    return (*step)["label"];
}
}  // namespace undo
