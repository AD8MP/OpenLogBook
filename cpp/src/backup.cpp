#include "backup.h"
#include "adif.h"
#include "bands.h"
#include <regex>
#include <algorithm>
#include <cmath>

// ---------- backups ----------
StrVec make_backup(LogDB& logdb, const Str& folder, const Str& reason, int keep, bool with_adif, const Str& station_call) {
    if (folder.empty()) throw BackupError("No backup folder set (Settings > Backup)");
    if (!u::make_dirs(folder) || !u::dir_exists(folder)) throw BackupError("Backup folder not available: " + folder);
    Str stamp = u::utc_str("%Y%m%d_%H%M%S");
    Str call = u::replace_all(station_call.empty() ? "log" : station_call, "/", "-");
    Str base = u::path_join(folder, "openlogbook_" + call + "_" + stamp + "_" + reason);
    StrVec written;
    if (!logdb.conn.backup_to(base + ".db")) throw BackupError("Could not write " + base + ".db");
    written.push_back(base + ".db");
    if (logdb.cfg) {
        if (!logdb.cfg->conn().backup_to(base + ".cfg")) throw BackupError("Could not write " + base + ".cfg");
        written.push_back(base + ".cfg");
    }
    const Str nets = backup_net_logs(base);
    if (!nets.empty()) written.push_back(nets);
    if (with_adif) {
        auto conn = logdb.new_connection();
        auto qsos = conn->query("SELECT * FROM qso ORDER BY qso_date, time_on");
        export_adif(qsos, base + ".adi");
        written.push_back(base + ".adi");
    }
    prune_backups(folder, keep);
    return written;
}
StrVec list_backups(const Str& folder) {
    StrVec files;
    if (folder.empty()) return files;
    for (auto pattern : {"openlogbook_*.db", "openhamlog_*.db", "hamlog_*.db"})   // the last two: made under earlier program names
        for (auto& n : u::list_dir(folder, pattern)) files.push_back(u::path_join(folder, n));
    std::stable_sort(files.begin(), files.end(), [](const Str& a, const Str& b) { return u::file_mtime(a) > u::file_mtime(b); });
    return files;
}
void prune_backups(const Str& folder, int keep) {
    keep = std::max(1, keep);
    auto all = list_backups(folder);
    for (size_t i = keep; i < all.size(); i++) {
        Str base = all[i].substr(0, all[i].size() - 3);
        for (auto ext : {".db", ".adi", ".cfg", ".netlogs"}) u::remove_file(base + ext);
    }
}
Str net_logs_path() { return u::path_join(u::data_dir(), "NetLogs.db"); }
Str backup_net_logs(const Str& base) {
    if (!u::file_exists(net_logs_path())) return "";
    Db d(net_logs_path());
    if (!d.backup_to(base + ".netlogs")) throw BackupError("Could not write " + base + ".netlogs");
    return base + ".netlogs";
}
void prune_net_logs(const Str& folder, int keep) {   // on a computer that uses the log of another one: there is no .db beside them
    StrVec v;
    for (auto& n : u::list_dir(folder, "openlogbook_*.netlogs"))
        if (!u::file_exists(u::path_join(folder, n.substr(0, n.size() - 8) + ".db"))) v.push_back(u::path_join(folder, n));
    std::sort(v.begin(), v.end(), [](const Str& a, const Str& b) { return u::file_mtime(a) > u::file_mtime(b); });
    for (size_t i = std::max(1, keep); i < v.size(); i++) u::remove_file(v[i]);
}
Str restore_net_logs(Db& to, const Str& path) {
    Db src(path);
    try {
        src.scalar("SELECT COUNT(name || started || notes) FROM net_session");
        src.scalar("SELECT COUNT(session_id || call || time_in) FROM net_checkin");
    } catch (std::exception&) { throw BackupError(u::basename(path) + " is not a backup of net logs."); }
    const Str safety = u::path_join(u::data_dir(), "NetLogs_before_restore_" + u::utc_str("%Y%m%d_%H%M%S") + ".db");
    if (!to.backup_to(safety)) throw BackupError("Could not save the present net logs first");
    std::lock_guard<std::recursive_mutex> g(to.mtx());
    sqlite3_backup* b = sqlite3_backup_init(to.handle(), "main", src.handle(), "main");
    if (!b) throw BackupError(to.err());
    sqlite3_backup_step(b, -1);
    if (sqlite3_backup_finish(b) != SQLITE_OK) throw BackupError(to.err());
    return safety;
}
Str restore_backup(LogDB& logdb, const Str& path) {
    if (!u::file_exists(path)) throw BackupError("Backup file not found");
    {
        try {
            Db test(path);
            test.scalar("SELECT COUNT(*) FROM qso");
        } catch (std::exception& e) {
            throw BackupError(Str("Not a OpenLogBook backup: ") + e.what());
        }
    }
    Str safety = u::path_join(u::dirname(logdb.path), "log_before_restore_" + u::utc_str("%Y%m%d_%H%M%S") + ".db");
    if (!logdb.backup(safety)) throw BackupError("Could not save the current log first");
    Db src(path);
    std::lock_guard<std::recursive_mutex> g(logdb.conn.mtx());
    sqlite3_backup* b = sqlite3_backup_init(logdb.conn.handle(), "main", src.handle(), "main");
    if (!b) throw BackupError("Restore failed: " + logdb.conn.err());
    sqlite3_backup_step(b, -1);
    if (sqlite3_backup_finish(b) != SQLITE_OK) throw BackupError("Restore failed: " + logdb.conn.err());
    return safety;
}

// ---------- POTA / SOTA ----------
static const std::regex POTA_RE("^[A-Z0-9]{1,4}-\\d{4,5}$");
static const std::regex SOTA_RE("^[A-Z0-9]{1,4}/[A-Z0-9]{2}-\\d{3}$");
static const std::regex WWFF_RE("^[A-Z0-9]{1,4}FF-\\d{4}$");
static const std::map<Str, Str> SOTA_BAND = {
    {"2190m", "136kHz"}, {"630m", "475kHz"}, {"160m", "1.8MHz"}, {"80m", "3.5MHz"}, {"60m", "5MHz"},
    {"40m", "7MHz"}, {"30m", "10MHz"}, {"20m", "14MHz"}, {"17m", "18MHz"}, {"15m", "21MHz"}, {"12m", "24MHz"},
    {"10m", "28MHz"}, {"6m", "50MHz"}, {"4m", "70MHz"}, {"2m", "144MHz"}, {"1.25m", "220MHz"},
    {"70cm", "433MHz"}, {"33cm", "900MHz"}, {"23cm", "1240MHz"}, {"13cm", "2.3GHz"}, {"3cm", "10GHz"}};

StrVec refs(const Str& text) {
    Str t = u::upper(text);
    for (auto& c : t) if (c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n') c = ',';
    return u::split(t, ',', true);
}
StrVec validate_refs(const Row& q) {
    StrVec w;
    struct C { const char* k; const std::regex* rx; const char* name; };
    C checks[] = {{"pota_ref", &POTA_RE, "POTA park"}, {"my_pota_ref", &POTA_RE, "POTA park"},
                  {"sota_ref", &SOTA_RE, "SOTA summit"}, {"my_sota_ref", &SOTA_RE, "SOTA summit"},
                  {"wwff_ref", &WWFF_RE, "WWFF ref"}, {"my_wwff_ref", &WWFF_RE, "WWFF ref"}};
    for (auto& c : checks)
        for (auto& r : refs(u::get(q, c.k)))
            if (!std::regex_match(r, *c.rx)) w.push_back("'" + r + "' doesn't look like a " + c.name + " reference");
    return w;
}
static Str fld(const Str& n, const Str& v) { return "<" + n + ":" + std::to_string(utf8_len(v)) + ">" + v + " "; }
static Str header(const Str& note) {
    Str ts = u::utc_str("%Y%m%d %H%M%S");
    return Str(APP_NAME) + " " + note + "\n" + fld("ADIF_VER", "3.1.4") + "\n" + fld("CREATED_TIMESTAMP", ts) + "\n" +
           fld("PROGRAMID", APP_NAME) + "\n" + fld("PROGRAMVERSION", APP_VERSION) + "\n<EOH>\n\n";
}
using Fields = std::vector<std::pair<Str, Str>>;
static Str rec(const Fields& f) {
    Str o;
    for (auto& kv : f) if (!kv.second.empty()) o += fld(kv.first, kv.second);
    return o + "<EOR>\n";
}
static Fields base(const Row& q, const Str& station_call) {
    Str sc = u::get(q, "station_callsign");
    return {{"STATION_CALLSIGN", sc.empty() ? station_call : sc}, {"OPERATOR", u::get(q, "operator")},
            {"CALL", u::get(q, "call")}, {"QSO_DATE", u::get(q, "qso_date")}, {"TIME_ON", u::get(q, "time_on").substr(0, 6)},
            {"BAND", u::get(q, "band")}, {"FREQ", u::get(q, "freq")}, {"MODE", u::get(q, "mode")},
            {"SUBMODE", u::get(q, "submode")}, {"RST_SENT", u::get(q, "rst_sent")}, {"RST_RCVD", u::get(q, "rst_rcvd")},
            {"TX_PWR", u::get(q, "tx_pwr")}, {"NAME", u::get(q, "name")}, {"STATE", u::get(q, "state")},
            {"GRIDSQUARE", u::get(q, "gridsquare")}, {"MY_GRIDSQUARE", u::get(q, "my_gridsquare")},
            {"MY_STATE", u::get(q, "my_state")}, {"MY_CNTY", u::get(q, "my_cnty")}};
}
static bool by_time(const Row& a, const Row& b) {
    Str ka = u::get(a, "qso_date") + u::get(a, "time_on"), kb = u::get(b, "qso_date") + u::get(b, "time_on");
    return ka < kb;
}
std::vector<Row> split_parks(const Row& q) {
    std::vector<Row> out;
    StrVec seen;
    for (auto& park : refs(u::get(q, "pota_ref"))) {
        if (std::find(seen.begin(), seen.end(), park) != seen.end()) continue;
        seen.push_back(park);
        out.push_back(q);
        out.back()["pota_ref"] = park;
    }
    if (out.empty()) out.push_back(q);
    return out;
}
int pota_contacts(const std::vector<Row>& activation) {
    std::map<Str, std::set<Str>> parks;   // station, band and mode -> their parks
    for (auto& q : activation) {
        auto& s = parks[u::get(q, "call") + "|" + u::get(q, "band") + "|" + u::get(q, "mode")];
        for (auto& p : refs(u::get(q, "pota_ref"))) s.insert(p);
    }
    int n = 0;
    for (auto& kv : parks) n += std::max<int>(1, (int)kv.second.size());
    return n;
}
std::map<ActKey, std::vector<Row>> pota_activations(const std::vector<Row>& qsos) {
    std::map<ActKey, std::vector<Row>> acts;
    for (auto& q : qsos)
        for (auto& park : refs(u::get(q, "my_pota_ref")))
            for (auto& one : split_parks(q)) acts[{park, u::get(q, "qso_date")}].push_back(one);
    for (auto& kv : acts) std::stable_sort(kv.second.begin(), kv.second.end(), by_time);
    return acts;
}
Str pota_filename(const Str& call, const Str& park, const Str& date) {
    return u::replace_all(call, "/", "-") + "@" + park + "-" + date + ".adi";
}
static void write_or_throw(const Str& path, const Str& s) {
    if (!u::write_file(path, s)) throw std::runtime_error("Cannot write " + path);
}
int write_pota_file(const Str& path, const Str& station_call, const Str& park, const std::vector<Row>& qsos) {
    Str s = header("POTA activation log " + park);
    for (auto& q : qsos) {
        auto their = refs(u::get(q, "pota_ref"));
        Fields f = base(q, station_call);
        f.insert(f.end(), {{"MY_SIG", "POTA"}, {"MY_SIG_INFO", park}, {"MY_POTA_REF", park}});
        if (!their.empty()) f.insert(f.end(), {{"SIG", "POTA"}, {"SIG_INFO", their[0]}, {"POTA_REF", u::join(their, ",")}});
        s += rec(f);
    }
    write_or_throw(path, s);
    return (int)qsos.size();
}
std::vector<std::pair<Str, int>> export_pota(const Str& folder, const Str& station_call,
                                             const std::map<ActKey, std::vector<Row>>& acts, const std::vector<ActKey>& keys) {
    std::vector<std::pair<Str, int>> written;
    for (auto& k : keys) {
        auto& qsos = acts.at(k);
        Str call = u::get(qsos[0], "station_callsign");
        if (call.empty()) call = station_call;
        Str path = u::path_join(folder, pota_filename(call, k.park, k.date));
        write_pota_file(path, call, k.park, qsos);
        written.push_back({path, (int)qsos.size()});
    }
    return written;
}
// ---------- WWFF and Tiles on the Air ----------
static std::vector<Activation> group_activations(const std::vector<Row>& qsos, const Str& station_call,
                                                 const std::function<StrVec(const Row&)>& places) {
    std::map<std::tuple<Str, Str, Str>, std::vector<Row>> m;   // by date, place and callsign used
    for (auto& q : qsos) {
        Str call = u::upper(u::get(q, "station_callsign"));
        if (call.empty()) call = station_call;
        StrVec seen;
        for (auto& p : places(q)) {
            if (std::find(seen.begin(), seen.end(), p) != seen.end()) continue;
            seen.push_back(p);
            m[{u::get(q, "qso_date"), p, call}].push_back(q);
        }
    }
    std::vector<Activation> out;
    for (auto& [k, v] : m) {
        std::stable_sort(v.begin(), v.end(), by_time);
        out.push_back({std::get<1>(k), std::get<0>(k), std::get<2>(k), v});
    }
    return out;
}
std::vector<Activation> wwff_activations(const std::vector<Row>& qsos, const Str& station_call) {
    return group_activations(qsos, station_call, [](const Row& q) { return refs(u::get(q, "my_wwff_ref")); });
}
Str tile_of(const Str& grid) {
    static const std::regex rx("^[A-R]{2}[0-9]{2}[A-X]{2}");
    const Str g = u::upper(u::trim(grid));
    return std::regex_search(g, rx) ? g.substr(0, 6) : "";
}
std::vector<Activation> tiles_activations(const std::vector<Row>& qsos, const Str& station_call, const Str& tile, int& no_tile) {
    no_tile = 0;
    return group_activations(qsos, station_call, [&](const Row& q) {
        const Str t = tile.empty() ? tile_of(u::get(q, "my_gridsquare")) : tile_of(tile);
        if (t.empty()) no_tile++;
        return t.empty() ? StrVec() : StrVec{t};
    });
}
static Fields public_base(const Row& q, const Str& call) {   // these logs can be read by others: no names in them
    Fields f = base(q, call), out;
    for (auto& kv : f) if (kv.first != "NAME") out.push_back(kv);
    out[0].second = call;
    return out;
}
// WWFF asks for "CALL @ REF YYYYMMDD.adi", MY_SIG / MY_SIG_INFO, and SIG / SIG_INFO for park to park
Str write_wwff(const Str& folder, const Activation& a) {
    Str s = header("WWFF activation log " + a.ref);
    for (auto& q : a.qsos) {
        StrVec their = refs(u::get(q, "wwff_ref"));
        if (their.empty()) their.push_back("");
        for (auto& t : their) {   // a station in two areas: an entry for each
            Fields f = public_base(q, a.call);
            f.insert(f.end(), {{"MY_SIG", "WWFF"}, {"MY_SIG_INFO", a.ref}, {"MY_WWFF_REF", a.ref}});
            if (!t.empty()) f.insert(f.end(), {{"SIG", "WWFF"}, {"SIG_INFO", t}, {"WWFF_REF", t}});
            s += rec(f);
        }
    }
    const Str path = u::path_join(folder, u::replace_all(a.call, "/", "-") + " @ " + a.ref + " " + a.date + ".adi");
    write_or_throw(path, s);
    return path;
}
// Tiles reads STATION_CALLSIGN and MY_GRIDSQUARE; a grid that is not in the tile gives way to it
Str write_tiles(const Str& folder, const Activation& a) {
    static const std::regex theirs("Tiles on the Air ([A-R]{2}[0-9]{2}[A-X]{2})", std::regex::icase);
    Str s = header("Tiles on the Air activation log " + a.ref);
    for (auto& q : a.qsos) {
        Fields f = public_base(q, a.call);
        if (tile_of(u::get(q, "my_gridsquare")) != a.ref)
            for (auto& kv : f) {
                if (kv.first == "MY_GRIDSQUARE") kv.second = a.ref.substr(0, 4) + u::lower(a.ref.substr(4));
                if (kv.first == "MY_STATE" || kv.first == "MY_CNTY") kv.second.clear();   // those of the other grid
            }
        f.insert(f.end(), {{"MY_SIG", "TILES"}, {"MY_SIG_INFO", a.ref}});
        std::smatch m;
        const Str comment = u::get(q, "comment");
        if (std::regex_search(comment, m, theirs)) f.insert(f.end(), {{"SIG", "TILES"}, {"SIG_INFO", u::upper(m[1].str())}});
        s += rec(f);
    }
    const Str path = u::path_join(folder, u::replace_all(a.call, "/", "-") + "@" + a.ref + "-" + a.date + ".adi");
    write_or_throw(path, s);
    return path;
}
int write_pota_hunter(const Str& path, const Str& station_call, const std::vector<Row>& qsos) {
    Str s = header("POTA hunter log");
    int n = 0;
    std::vector<Row> all;
    for (auto& q : qsos) for (auto& one : split_parks(q)) all.push_back(one);
    for (auto& q : all) {
        auto their = refs(u::get(q, "pota_ref"));
        if (their.empty()) continue;
        Fields f = base(q, station_call);
        f.insert(f.end(), {{"SIG", "POTA"}, {"SIG_INFO", their[0]}, {"POTA_REF", u::join(their, ",")}});
        auto mine = refs(u::get(q, "my_pota_ref"));
        if (!mine.empty()) f.insert(f.end(), {{"MY_SIG", "POTA"}, {"MY_SIG_INFO", mine[0]}, {"MY_POTA_REF", u::join(mine, ",")}});
        s += rec(f);
        n++;
    }
    write_or_throw(path, s);
    return n;
}
std::vector<Row> sota_select(const std::vector<Row>& qsos, const Str& role) {
    std::vector<Row> out;
    for (auto& q : qsos) {
        bool mine = !u::get(q, "my_sota_ref").empty(), theirs = !u::get(q, "sota_ref").empty();
        if ((role == "activator" && mine) || (role == "chaser" && theirs) || (role == "all" && (mine || theirs))) out.push_back(q);
    }
    std::stable_sort(out.begin(), out.end(), by_time);
    return out;
}
int write_sota_adif(const Str& path, const Str& station_call, const std::vector<Row>& qsos) {
    Str s = header("SOTA log");
    for (auto& q : qsos) {
        Fields f = base(q, station_call);
        f.insert(f.end(), {{"MY_SOTA_REF", u::upper(u::get(q, "my_sota_ref"))}, {"SOTA_REF", u::upper(u::get(q, "sota_ref"))},
                           {"COMMENT", u::get(q, "comment")}});
        s += rec(f);
    }
    write_or_throw(path, s);
    return (int)qsos.size();
}
int write_sota_csv(const Str& path, const Str& station_call, const std::vector<Row>& qsos) {
    Str s;
    for (auto& q : qsos) {
        Str d = u::get(q, "qso_date");
        Str date = d.size() >= 8 ? d.substr(6, 2) + "/" + d.substr(4, 2) + "/" + d.substr(2, 2) : d;
        auto bi = SOTA_BAND.find(u::get(q, "band"));
        Str band = bi == SOTA_BAND.end() ? "" : bi->second;
        if (band.empty() && !u::get(q, "freq").empty()) band = u::get(q, "freq") + "MHz";
        Str mode = u::upper(u::get(q, "submode").empty() ? u::get(q, "mode") : u::get(q, "submode"));
        if (mode == "USB" || mode == "LSB") mode = "SSB";
        else if (mode == "MFSK") mode = "DATA";
        if (mode != "CW" && mode != "SSB" && mode != "FM" && mode != "AM") mode = mode.empty() ? "" : "DATA";
        Str sc = u::get(q, "station_callsign");
        StrVec row = {"V2", sc.empty() ? station_call : sc, u::upper(u::get(q, "my_sota_ref")), date,
                      u::get(q, "time_on").substr(0, 4), band, mode, u::get(q, "call"), u::upper(u::get(q, "sota_ref")),
                      u::replace_all(u::get(q, "comment"), ",", " ")};
        for (size_t i = 0; i < row.size(); i++) { if (i) s += ","; s += u::csv_escape(row[i]); }
        s += "\r\n";
    }
    write_or_throw(path, s);
    return (int)qsos.size();
}

// ---------- browser maps ----------
const std::vector<std::pair<Str, Str>> BAND_COLORS = {
    {"160m", "#7f3c8d"}, {"80m", "#11a579"}, {"60m", "#3969ac"}, {"40m", "#f2b701"}, {"30m", "#e73f74"},
    {"20m", "#80ba5a"}, {"17m", "#e68310"}, {"15m", "#008695"}, {"12m", "#cf1c90"}, {"10m", "#f97b72"},
    {"6m", "#4b4b8f"}, {"2m", "#a5aa99"}, {"70cm", "#222"}};
Str html_escape(const Str& s) {
    Str o;
    for (char c : s) {
        switch (c) {
            case '&': o += "&amp;"; break; case '<': o += "&lt;"; break; case '>': o += "&gt;"; break;
            case '"': o += "&quot;"; break; case '\'': o += "&#x27;"; break; default: o += c;
        }
    }
    return o;
}
static const char* TEMPLATE = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>%TITLE%</title>
<meta name="viewport" content="width=device-width, initial-scale=1">
<link rel="stylesheet" href="https://unpkg.com/leaflet@1.9.4/dist/leaflet.css">
<script src="https://unpkg.com/leaflet@1.9.4/dist/leaflet.js"></script>
<style>
 html,body,#map{height:100%;margin:0;font-family:Segoe UI,Arial,sans-serif}
 .info{position:absolute;top:10px;right:10px;z-index:1000;background:#fff;padding:10px 14px;
       border-radius:6px;box-shadow:0 1px 6px rgba(0,0,0,.35);font-size:14px;max-width:340px}
 .info h3{margin:0 0 6px 0;font-size:16px}
 .legend span{display:inline-block;width:22px;height:0;border-top:3px solid;margin-right:6px;vertical-align:middle}
</style></head><body>
<div id="map"></div>
<div class="info">%INFO%</div>
<script>
const DATA = %DATA%;
if (typeof L === 'undefined') {
  document.body.innerHTML = '<p style="padding:20px">The map needs an internet connection to load map tiles.</p>' +
     '<div style="padding:0 20px">' + document.querySelector('.info')?.innerHTML + '</div>';
} else {
  const map = L.map('map', {worldCopyJump: false});
  L.tileLayer('https://{s}.tile.openstreetmap.org/{z}/{x}/{y}.png', {
    maxZoom: 18, attribution: '&copy; OpenStreetMap contributors'}).addTo(map);
  const bounds = [];
  if (DATA.home) {
    L.circleMarker(DATA.home.ll, {radius: 8, color: '#b00', fillColor: '#f33', fillOpacity: 0.9})
      .addTo(map).bindPopup(DATA.home.label);
    bounds.push(DATA.home.ll);
  }
  for (const p of DATA.points) {
    L.circleMarker(p.ll, {radius: DATA.points.length > 1 ? 5 : 8, color: p.color || '#06c',
      fillColor: p.color || '#39f', fillOpacity: 0.85}).addTo(map).bindPopup(p.label);
    bounds.push(p.ll);
  }
  for (const l of DATA.lines) {
    L.polyline(l.pts, {color: l.color, weight: l.weight || 2, dashArray: l.dash || null, opacity: 0.8}).addTo(map);
    if (l.fit) l.pts.forEach(x => bounds.push(x));
  }
  if (bounds.length > 1) map.fitBounds(bounds, {padding: map.getSize().multiplyBy(0.1)});
  else if (bounds.length === 1) map.setView(bounds[0], 5);
  else map.setView([20, 0], 2);
}
</script></body></html>)HTML";

static Json ll_json(double lat, double lon) {
    Json a = Json::array();
    a.push(Json(std::round(lat * 10000) / 10000));
    a.push(Json(std::round(lon * 10000) / 10000));
    return a;
}
static Json pts_json(const std::vector<LatLon>& pts) {
    Json a = Json::array();
    for (auto& p : pts) a.push(ll_json(p.lat, p.lon));
    return a;
}
static Str write_and_open(const Str& name, const Str& title, const Str& info, const Json& data) {
    Str d = u::path_join(u::data_dir(), "maps");
    u::make_dirs(d);
    Str path = u::path_join(d, name);
    Str page = u::replace_all(TEMPLATE, "%TITLE%", html_escape(title));
    page = u::replace_all(page, "%INFO%", info);
    page = u::replace_all(page, "%DATA%", data.dump());
    write_or_throw(path, page);
    u::open_shell(path);
    return path;
}
Str show_contact_web(const Row& info, const Str& my_grid, const Str& my_call, const Str& units, bool long_path) {
    auto la = u::to_double(u::get(info, "lat")), lo = u::to_double(u::get(info, "lon"));
    double lat, lon;
    if (la && lo) { lat = *la; lon = *lo; }
    else {
        auto ll = grid_to_latlon(u::get(info, "gridsquare"));
        if (!ll) throw std::runtime_error("No location known for this station");
        lat = ll->lat; lon = ll->lon;
    }
    auto home = grid_to_latlon(my_grid);
    Str call = html_escape(u::get(info, "call"));
    StrVec lab;
    for (auto k : {"name", "qth", "state", "country", "gridsquare"}) if (!u::get(info, k).empty()) lab.push_back(html_escape(u::get(info, k)));
    Json data = Json::object();
    data["home"] = Json();
    Json pt = Json::object(); pt["ll"] = ll_json(lat, lon); pt["label"] = "<b>" + call + "</b><br>" + u::join(lab, "<br>");
    data["points"] = Json::array(); data["points"].push(pt);
    data["lines"] = Json::array();
    Str rows = "<h3>" + call + "</h3>";
    for (auto& l : lab) rows += l + "<br>";
    if (home) {
        Json h = Json::object(); h["ll"] = ll_json(home->lat, home->lon);
        h["label"] = "<b>" + html_escape(my_call.empty() ? "My station" : my_call) + "</b><br>" + html_escape(my_grid);
        data["home"] = h;
        double dist, brg;
        distance_bearing(home->lat, home->lon, lat, lon, dist, brg);
        Json sp = Json::object(); sp["pts"] = pts_json(path_points(home->lat, home->lon, brg, dist));
        sp["color"] = "#d00"; sp["weight"] = 3; sp["fit"] = true;
        data["lines"].push(sp);
        double lp = EARTH_CIRCUMFERENCE_KM - dist, lb = std::fmod(brg + 180, 360);
        if (long_path) {
            Json l = Json::object(); l["pts"] = pts_json(path_points(home->lat, home->lon, lb, lp, 256));
            l["color"] = "#555"; l["dash"] = "6 6";
            data["lines"].push(l);
        }
        rows += u::fmt("<hr><b>Short path:</b> %s @ %.0f&deg; %s<br>", fmt_dist(dist, units).c_str(), brg, compass(brg).c_str());
        rows += u::fmt("<b>Long path:</b> %s @ %.0f&deg; %s<br>", fmt_dist(lp, units).c_str(), lb, compass(brg + 180).c_str());
        rows += "<div class=\"legend\"><span style=\"border-color:#d00\"></span>short path<br>"
                "<span style=\"border-color:#555;border-top-style:dashed\"></span>long path</div>";
    } else rows += "<hr><i>Set your grid square in Settings to see distance and paths.</i>";
    Str q = u::get(info, "loc_quality");
    if (q == "state" || q == "country") rows += "<br><i>Location approximate (" + q + " centre)</i>";
    return write_and_open("contact_map.html", "Map - " + u::get(info, "call"), rows, data);
}
Str show_log_web(const std::vector<Row>& qsos, const Str& my_grid, const Str& my_call, const Str& units, bool paths) {
    auto home = grid_to_latlon(my_grid);
    Json data = Json::object();
    data["home"] = Json();
    data["points"] = Json::array();
    data["lines"] = Json::array();
    if (home) {
        Json h = Json::object(); h["ll"] = ll_json(home->lat, home->lon);
        h["label"] = "<b>" + html_escape(my_call.empty() ? "My station" : my_call) + "</b>";
        data["home"] = h;
    }
    std::vector<Str> order;
    std::map<Str, std::pair<LatLon, std::vector<const Row*>>> by_call;
    for (auto& q : qsos) {
        auto la = u::to_double(u::get(q, "lat")), lo = u::to_double(u::get(q, "lon"));
        std::optional<LatLon> ll;
        if (la && lo) ll = LatLon{*la, *lo};
        else ll = grid_to_latlon(u::get(q, "gridsquare"));
        if (!ll) continue;
        Str c = u::get(q, "call");
        if (!by_call.count(c)) { order.push_back(c); by_call[c] = {*ll, {}}; }
        by_call[c].second.push_back(&q);
    }
    double far_d = 0; Str far_c;
    std::map<Str, LatLon> starts;
    auto color_of = [](const Str& band) {
        for (auto& kv : BAND_COLORS) if (kv.first == band) return kv.second;
        return Str("#06c");
    };
    for (auto& c : order) {
        auto& [ll, qs] = by_call[c];
        const Row& q0 = *qs[0];
        Str color = color_of(u::get(q0, "band"));
        Str lines;
        for (size_t i = 0; i < qs.size() && i < 8; i++) {
            const Row& x = *qs[i];
            Str m = u::get(x, "submode").empty() ? u::get(x, "mode") : u::get(x, "submode");
            lines += "<br>" + html_escape(fmt_date(u::get(x, "qso_date"))) + " " + html_escape(u::get(x, "band")) + " " + html_escape(m);
        }
        Json p = Json::object();
        p["ll"] = ll_json(ll.lat, ll.lon);
        p["label"] = "<b>" + html_escape(c) + "</b> " + html_escape(u::get(q0, "name")) + "<br>" + html_escape(u::get(q0, "country")) + lines;
        p["color"] = color;
        data["points"].push(p);
        for (auto& mg : u::split(u::get(q0, "my_grids"), '|')) {   // a path from each My Grid, "" = home
            auto from = mg.empty() ? home : grid_to_latlon(mg);
            if (!from) continue;
            double d, b;
            distance_bearing(from->lat, from->lon, ll.lat, ll.lon, d, b);
            if (d > far_d) { far_d = d; far_c = c; }
            if (paths) {
                Json l = Json::object(); l["pts"] = pts_json(path_points(from->lat, from->lon, b, d, 48));
                l["color"] = color; l["weight"] = 1;
                data["lines"].push(l);
                if (!mg.empty()) starts[mg] = *from;
            }
        }
    }
    for (auto& [mg, at] : starts) {
        Json p = Json::object();
        p["ll"] = ll_json(at.lat, at.lon);
        p["label"] = "<b>My grid " + html_escape(mg) + "</b>";
        p["color"] = "#d50000";
        data["points"].push(p);
    }
    Str info = u::fmt("<h3>Log map</h3>%d stations plotted from %d QSOs", (int)order.size(), (int)qsos.size());
    if (!far_c.empty()) info += "<br>Farthest: " + html_escape(far_c) + " (" + fmt_dist(far_d, units) + ")";
    info += "<div class=\"legend\" style=\"margin-top:6px\">";
    for (auto& kv : BAND_COLORS) info += "<span style=\"border-color:" + kv.second + "\"></span>" + kv.first + " ";
    info += "</div>";
    return write_and_open("log_map.html", "OpenLogBook - Log Map", info, data);
}
