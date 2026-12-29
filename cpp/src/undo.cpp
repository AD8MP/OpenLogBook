#include "undo.h"
#include <algorithm>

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
    // the room of forgotten steps is given back once it is over 4 MB and more than half the file
    long long pages = u::to_int(store.scalar("PRAGMA page_count", {}, "0")).value_or(0);
    long long freep = u::to_int(store.scalar("PRAGMA freelist_count", {}, "0")).value_or(0);
    if (freep * 4096 > 4 << 20 && freep * 2 > pages) try { store.exec("VACUUM"); } catch (std::exception&) {}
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

void save(Db& store, LogDB& log, const Str& scope, const Str& label, const std::vector<long long>& ids, bool deleting,
          StrVec cols) {
    if (!cols.empty() && !deleting) {   // only the fields that change: {"cols": [...], "rows": [[id, value, ...], ...]}
        for (Str c : {"updated", "qrzcom_qso_upload_status"}) cols.push_back(c);
        StrVec keep;
        for (auto& c : cols) if ((is_qso_column(c) || c == "updated") && std::find(keep.begin(), keep.end(), c) == keep.end()) keep.push_back(c);
        if (ids.empty()) return;
        Str sel = "id";
        Json names = Json::array(), arr = Json::array();
        for (auto& c : keep) { sel += "," + sql_quote_ident(c); names.push(Json(c)); }
        for (size_t i = 0; i < ids.size(); i += 500) {
            StrVec marks;
            Params p;
            for (size_t k = i; k < ids.size() && k < i + 500; k++) { marks.push_back("?"); p.push_back(ids[k]); }
            for (auto& r : log.conn.query("SELECT " + sel + " FROM qso WHERE id IN (" + u::join(marks, ",") + ")", p)) {
                Json one = Json::array();
                one.push(Json(r["id"]));
                for (auto& c : keep) one.push(Json(r[c]));
                arr.push(one);
            }
        }
        Json o = Json::object();
        o["cols"] = names;
        o["rows"] = arr;
        ensure(store);
        store.run("INSERT INTO undo (scope, at, label, kind, nrows, rows) VALUES (?,?,?,?,?,?)",
                  {scope, u::utc_str("%Y-%m-%d %H:%M:%S"), label, Str("fields"), (long long)arr.a.size(), o.dump()});
        prune(store, scope);
        return;
    }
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

// A contact goes to QRZ once: when it was sent after the step that is taken back, it stays marked as being there.
static Row on_qrz(LogDB& log, long long id) {
    auto q = log.conn.one("SELECT qrzcom_qso_upload_status AS s, qrzcom_qso_upload_date AS d, qrz_logid AS l FROM qso WHERE id=?", {id});
    return q && ((*q)["s"] == "Y" || (*q)["s"] == "M") ? *q : Row();
}
static void still_on_qrz(LogDB& log, long long id, Row& was) {
    if (was.empty() || !on_qrz(log, id).empty()) return;
    log.conn.run("UPDATE qso SET qrzcom_qso_upload_status='M', qrzcom_qso_upload_date=?, qrz_logid=? WHERE id=?", {was["d"], was["l"], id});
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
    if ((*step)["kind"] == "fields") {   // some fields of contacts: put back as they were
        Json o = Json::parse((*step)["rows"], &ok);
        if (!ok || o["cols"].t != Json::Array || o["rows"].t != Json::Array) throw DbError("The undo information is damaged.");
        Str sets;
        std::vector<bool> has;   // a step kept by an older version may name a field that is gone
        for (auto& c : o["cols"].a) {
            has.push_back(is_qso_column(c.str()) || c.str() == "updated");
            if (has.back()) sets += (sets.empty() ? "" : ",") + sql_quote_ident(c.str()) + "=?";
        }
        Tx tx(log.conn);
        for (auto& r : o["rows"].a) {
            if (r.a.size() != o["cols"].a.size() + 1) continue;
            long long id = u::to_int(r.a[0].str()).value_or(0);
            if (!id || !log.conn.one("SELECT id FROM qso WHERE id=?", {id})) continue;   // deleted since
            Params p;
            for (size_t i = 1; i < r.a.size(); i++) if (has[i - 1]) p.push_back(r.a[i].str());
            p.push_back(id);
            Row was = on_qrz(log, id);
            log.conn.run("UPDATE qso SET " + sets + " WHERE id=?", p);
            still_on_qrz(log, id, was);
            if (ids) ids->push_back(id);
        }
        tx.commit();
        store.run("DELETE FROM undo WHERE n=?", {u::to_int((*step)["n"]).value_or(0)});
        return (*step)["label"];
    }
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
                Row was = on_qrz(log, id);
                log.conn.run("UPDATE qso SET " + sets + " WHERE id=?", p);
                still_on_qrz(log, id, was);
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
