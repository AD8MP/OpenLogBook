#include "datasources.h"
#include "bands.h"
#include "unzip.h"
#include <algorithm>
#include "net.h"
#include <windows.h>
#include <regex>
#include <fstream>
#include <filesystem>

#include <mutex>

const std::vector<DownloadSource>& download_sources() {
    static const std::vector<DownloadSource> v = {
        {"fcc", "USA callsigns (FCC)", "https://data.fcc.gov/download/pub/uls/complete/l_amat.zip",
         "FCC ULS amateur licences, a zip of about 190 MB, renewed every Sunday"},
        {"ised", "Canada callsigns (ISED)", "https://apc-cap.ic.gc.ca/datafiles/amateur_delim.zip", "ISED amateur list, a small zip"},
        {"cty", "Country prefixes", "https://www.country-files.com/cty/cty.csv", "cty.csv from country-files.com"},
        {"pota_parks", "POTA park list", "https://pota.app/all_parks_ext.csv", "every POTA park, used by Update grids from POTA parks"},
        {"wwff", "WWFF directory", "https://wwff.co/wwff-data/wwff_directory.csv", "every WWFF area, used by Fill in My WWFF from POTA parks"},
        {"solar", "Solar data", "https://www.hamqsl.com/solarxml.php", "solar flux and band conditions from N0NBH (hamqsl.com)"}};
    return v;
}
static std::mutex g_url_mtx;
static Settings g_urls;
void set_download_urls(const Settings& s) {
    std::lock_guard<std::mutex> g(g_url_mtx);
    g_urls.clear();
    for (auto& d : download_sources()) g_urls[d.key] = u::trim(u::get(s, "url_" + d.key));
}
Str download_url(const Str& key) {
    {
        std::lock_guard<std::mutex> g(g_url_mtx);
        Str v = u::get(g_urls, key);
        if (!v.empty()) return v;
    }
    for (auto& d : download_sources()) if (d.key == key) return d.def;
    return "";
}

static const std::map<Str, Str> FCC_CLASS = {{"E", "Extra"}, {"A", "Advanced"}, {"G", "General"},
                                             {"T", "Technician"}, {"N", "Novice"}, {"P", "Technician Plus"}};

Str downloads_dir() {
    Str d = u::path_join(u::data_dir(), "downloads");
    u::make_dirs(d);
    return d;
}
static Str now_str() { return u::utc_str("%Y-%m-%d %H:%M"); }
static void set_meta(Db& c, const Str& k, const Str& v) { c.run("INSERT OR REPLACE INTO meta(key, value) VALUES (?, ?)", {k, v}); }

void download(const Str& url, const Str& dest, ProgressFn progress, std::atomic<bool>* cancel) {
    double last = 0;
    bool cancelled = false;
    Str err = http_download(url, dest, [&](int64_t done, int64_t total) {
        if (cancel && *cancel) { cancelled = true; throw Cancelled(); }
        if (progress && u::mono_seconds() - last > 0.25) { progress(done, total); last = u::mono_seconds(); }
    }, 60000);
    if (cancelled) throw Cancelled();
    if (!err.empty()) throw std::runtime_error(err);
}

// Read a text file line by line, calling fn(line) without the line ending.
template <class F> static void each_line(const Str& path, F fn) {
    std::ifstream f(std::filesystem::path(u::W(path)), std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read " + path);
    Str line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        fn(line);
    }
}

long long update_fcc(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel, const Str& zp) {
    if (!status) status = [](const Str&) {};
    Str zip_path = zp;
    if (zip_path.empty()) {
        zip_path = u::path_join(downloads_dir(), "l_amat.zip");
        status("Downloading FCC amateur database (~190 MB)...");
        Str url = u::env("HAMLOG_FCC_URL");   // test: a small file from a local server
        download(url.empty() ? download_url("fcc") : url, zip_path, progress, cancel);
    }
    struct DropZip {   // the downloaded zip is not needed once its contents are in callbook.db (a file you chose is kept)
        Str path; bool ours, done = false;
        ~DropZip() { if (ours && done) u::remove_file(path); }
    } drop{zip_path, zp.empty()};
    status("Unpacking FCC files...");
    StrVec names = zip_names(zip_path);
    auto find = [&](const Str& want) {
        for (auto& n : names) if (u::upper(u::basename(n)) == want) return n;
        throw std::runtime_error(want + " not found in " + u::basename(zip_path));
    };
    Str hd = find("HD.DAT"), en = find("EN.DAT"), am = find("AM.DAT");
    Str folder = u::path_join(downloads_dir(), "fcc_tmp");
    u::make_dirs(folder);
    auto unpacked = [&](const Str& member) { return u::path_join(folder, u::basename(member)); };
    for (auto& m : {hd, en, am}) { if (cancel && *cancel) throw Cancelled(); zip_extract(zip_path, m, unpacked(m)); }
    status("Reading FCC files...");
    auto conn = cb.connect();
    conn->exec("PRAGMA synchronous=OFF");
    conn->exec(R"(
        DROP TABLE IF EXISTS temp.hd; DROP TABLE IF EXISTS temp.en; DROP TABLE IF EXISTS temp.am;
        CREATE TEMP TABLE hd (usi TEXT PRIMARY KEY, call TEXT, grant_date TEXT, expires TEXT);
        CREATE TEMP TABLE en (usi TEXT PRIMARY KEY, name TEXT, first TEXT, last TEXT, addr1 TEXT,
                              city TEXT, state TEXT, zip TEXT, frn TEXT);
        CREATE TEMP TABLE am (usi TEXT PRIMARY KEY, class TEXT);
    )");
    auto check = [&] { if (cancel && *cancel) throw Cancelled(); };
    auto load = [&](const Str& member, const char* sql, const char* what, auto mk) {
        Tx tx(*conn);
        Stmt st(*conn, sql);
        long long n = 0;
        each_line(unpacked(member), [&](const Str& raw) {
            Str line = u::latin1_to_utf8(raw);
            StrVec f = u::split(line, '|');
            Params p;
            if (mk(f, p)) { st.bind(p); st.step(); st.reset(); }
            if (++n % 20000 == 0) { status(u::fmt("FCC %s: %s records read", what, u::commas(n).c_str())); check(); }
        });
        tx.commit();
    };
    load(hd, "INSERT OR REPLACE INTO hd VALUES (?,?,?,?)", "licences", [](const StrVec& f, Params& p) {
        if (f.size() > 8 && f[0] == "HD" && f[5] == "A") { p = {f[1], u::upper(f[4]), f[7], f[8]}; return true; }
        return false;
    });
    load(en, "INSERT OR REPLACE INTO en VALUES (?,?,?,?,?,?,?,?,?)", "names/addresses", [](const StrVec& f, Params& p) {
        if (f.size() > 22 && f[0] == "EN" && (f[5] == "L" || f[5].empty())) {
            StrVec parts;
            for (int i : {8, 9, 10, 11}) if (!f[i].empty()) parts.push_back(f[i]);
            Str full = parts.empty() ? f[7] : u::join(parts, " ");
            p = {f[1], u::trim(full), f[8], f[10], f[15], f[16], f[17], f[18].substr(0, 5), f[22]};
            return true;
        }
        return false;
    });
    load(am, "INSERT OR REPLACE INTO am VALUES (?,?)", "licence classes", [](const StrVec& f, Params& p) {
        if (f.size() > 5 && f[0] == "AM") {
            auto it = FCC_CLASS.find(f[5]);
            p = {f[1], it == FCC_CLASS.end() ? f[5] : it->second};
            return true;
        }
        return false;
    });
    status("Building FCC callbook table...");
    long long count;
    {
        Tx tx(*conn);
        conn->exec("DELETE FROM callbook WHERE source='FCC'");
        conn->exec(R"(
            INSERT OR REPLACE INTO callbook (call, name, first, last, addr1, city, state, zip, country,
                                             license_class, grant_date, expires, frn, source)
            SELECT hd.call, en.name, en.first, en.last, en.addr1, en.city, en.state, en.zip,
                   'United States', COALESCE(am.class, ''), hd.grant_date, hd.expires, en.frn, 'FCC'
            FROM hd JOIN en ON en.usi = hd.usi LEFT JOIN am ON am.usi = hd.usi
        )");
        count = std::stoll(conn->scalar("SELECT COUNT(*) FROM callbook WHERE source='FCC'", {}, "0"));
        set_meta(*conn, "fcc_updated", now_str());
        set_meta(*conn, "fcc_count", std::to_string(count));
        tx.commit();
    }
    conn->exec("DROP TABLE temp.hd; DROP TABLE temp.en; DROP TABLE temp.am;");
    for (auto& m : {hd, en, am}) u::remove_file(unpacked(m));
    RemoveDirectoryW(u::W(folder).c_str());
    status("FCC update complete: " + u::commas(count) + " active licences");
    drop.done = true;
    return count;
}

static Str ised_class(const std::map<Str, Str>& r) {
    auto q = [&](char k) { auto it = r.find(Str("qual_") + k); return it == r.end() ? Str() : u::trim(it->second); };
    StrVec parts;
    if (!q('a').empty()) parts.push_back("Basic");
    if (!q('d').empty()) parts.push_back("Honours");
    if (!q('c').empty()) parts.push_back("Advanced");
    if (!q('b').empty() || !q('e').empty()) parts.push_back("Morse");
    return u::join(parts, "+");
}

long long update_ised(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel, const Str& zp) {
    if (!status) status = [](const Str&) {};
    Str zip_path = zp;
    if (zip_path.empty()) {
        zip_path = u::path_join(downloads_dir(), "amateur_delim.zip");
        status("Downloading ISED Canada amateur database...");
        download(download_url("ised"), zip_path, progress, cancel);
    }
    status("Importing Canadian callsigns...");
    Str member;
    for (auto& n : zip_names(zip_path)) {
        Str b = u::lower(u::basename(n));
        if (u::starts(b, "amateur_delim") && u::ends(b, ".txt")) { member = n; break; }
    }
    if (member.empty()) throw std::runtime_error("amateur_delim.txt not found in " + u::basename(zip_path));
    Str folder = u::path_join(downloads_dir(), "ised_tmp");
    u::make_dirs(folder);
    Str file = u::path_join(folder, u::basename(member));
    zip_extract(zip_path, member, file);
    Str text = [&] { Str raw; u::read_file(file, raw); return u::valid_utf8(raw) ? raw : u::latin1_to_utf8(raw); }();
    u::remove_file(file);
    RemoveDirectoryW(u::W(folder).c_str());
    if (u::starts(text, "\xEF\xBB\xBF")) text = text.substr(3);
    auto lines = u::split(text, '\n');
    if (lines.empty()) throw std::runtime_error("ISED file is empty");
    StrVec head = u::csv_parse_line(lines[0], ';');
    for (auto& h : head) h = u::trim(h);
    auto conn = cb.connect();
    long long n = 0;
    {
        Tx tx(*conn);
        conn->exec("DELETE FROM callbook WHERE source='ISED'");
        Stmt st(*conn, R"(INSERT OR REPLACE INTO callbook (call, name, first, last, addr1, city, state, zip,
                          country, license_class, grant_date, expires, frn, source)
                          VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?))");
        for (size_t i = 1; i < lines.size(); i++) {
            if (u::trim(lines[i]).empty()) continue;
            StrVec f = u::csv_parse_line(lines[i], ';');
            std::map<Str, Str> r;
            for (size_t k = 0; k < head.size() && k < f.size(); k++) r[head[k]] = f[k];
            auto g = [&](const char* k) { auto it = r.find(k); return it == r.end() ? Str() : u::trim(it->second); };
            auto g2 = [&](const char* a, const char* b) { Str v = g(a); return v.empty() ? g(b) : v; };
            Str call = u::upper(g("callsign"));
            if (call.empty()) continue;
            Str first = g("first_name"), last = g("surname");
            Str name = u::trim(first + " " + last);
            if (name.empty()) name = g("club_name");
            st.bind({call, name, first, last, g2("address_line", "club_address"), u::title(g2("city", "club_city")),
                     g2("prov_cd", "club_prov_cd"), g2("postal_code", "club_postal_code"), "Canada", ised_class(r),
                     "", "", "", "ISED"});
            st.step(); st.reset();
            n++;
        }
        set_meta(*conn, "ised_updated", now_str());
        set_meta(*conn, "ised_count", std::to_string(n));
        tx.commit();
    }
    status("Canada update complete: " + u::commas(n) + " callsigns");
    return n;
}

void parse_cty_csv(const Str& text, std::vector<CtyEntity>& ents, std::vector<CtyPrefix>& pfx) {
    static const std::regex tok_re("^(=?)([A-Z0-9/]+)");
    static const std::regex cq_re("\\((\\d+)\\)"), it_re("\\[(\\d+)\\]"), ct_re("\\{(\\w+)\\}");
    for (auto& raw : u::split(text, '\n')) {
        Str line = u::trim(raw);
        if (line.empty()) continue;
        // split into at most 10 fields
        StrVec f; size_t start = 0;
        for (int k = 0; k < 9; k++) {
            size_t c = line.find(',', start);
            if (c == Str::npos) break;
            f.push_back(line.substr(start, c - start));
            start = c + 1;
        }
        f.push_back(line.substr(start));
        if (f.size() < 10) continue;
        auto lat = u::to_double(f[6]), lon = u::to_double(f[7]), gmt = u::to_double(f[8]);
        if (!lat || !lon || !gmt) continue;
        CtyEntity e{f[0], f[1], f[2], f[3], f[4], f[5], *lat, -*lon, -*gmt};   // file uses west-positive
        ents.push_back(e);
        Str plist = u::replace_all(f[9], ";", " ");
        for (auto& tok : u::split_ws(plist)) {
            Str up = u::upper(tok);
            std::smatch m;
            if (!std::regex_search(up, m, tok_re)) continue;
            CtyPrefix p;
            p.exact = m[1].length() ? 1 : 0;
            p.prefix = m[2];
            p.entity = f[0];
            std::smatch x;
            if (std::regex_search(tok, x, cq_re)) p.cqz = x[1];
            if (std::regex_search(tok, x, it_re)) p.ituz = x[1];
            if (std::regex_search(tok, x, ct_re)) p.cont = x[1];
            pfx.push_back(p);
        }
    }
}

long long update_cty(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel, const Str& p) {
    if (!status) status = [](const Str&) {};
    Str path = p;
    if (path.empty()) {
        path = u::path_join(downloads_dir(), "cty.csv");
        status("Downloading country prefix file...");
        download(download_url("cty"), path, progress, cancel);
    }
    Str raw;
    if (!u::read_file(path, raw)) throw std::runtime_error("Cannot read " + path);
    std::vector<CtyEntity> ents; std::vector<CtyPrefix> pfx;
    parse_cty_csv(u::latin1_to_utf8(raw), ents, pfx);
    if (ents.size() < 300) throw std::runtime_error("cty.csv looks incomplete - not imported");
    auto conn = cb.connect();
    Tx tx(*conn);
    conn->exec("DELETE FROM cty_entity");
    conn->exec("DELETE FROM cty_prefix");
    {
        Stmt st(*conn, "INSERT OR REPLACE INTO cty_entity VALUES (?,?,?,?,?,?,?,?,?)");
        for (auto& e : ents) { st.bind({e.prefix, e.name, e.dxcc, e.cont, e.cqz, e.ituz, e.lat, e.lon, e.gmt}); st.step(); st.reset(); }
        Stmt sp(*conn, "INSERT OR REPLACE INTO cty_prefix VALUES (?,?,?,?,?,?)");
        for (auto& x : pfx) { sp.bind({x.prefix, x.exact, x.entity, x.cqz, x.ituz, x.cont}); sp.step(); sp.reset(); }
    }
    set_meta(*conn, "cty_updated", now_str());
    set_meta(*conn, "cty_count", std::to_string(ents.size()));
    tx.commit();
    status(u::fmt("Country data updated: %d DXCC entities, %s prefixes", (int)ents.size(), u::commas(pfx.size()).c_str()));
    return (long long)ents.size();
}

// ---------- resolver ----------
void CountryResolver::reload() {
    entities_.clear(); prefix_.clear(); exact_.clear();
    auto conn = cb_.connect();
    for (auto& r : conn->query("SELECT * FROM cty_entity")) {
        CtyEntity e{r["prefix"], r["name"], r["dxcc"], r["cont"], r["cqz"], r["ituz"],
                    u::to_double(r["lat"]).value_or(0), u::to_double(r["lon"]).value_or(0), u::to_double(r["gmt"]).value_or(0)};
        entities_[e.prefix] = e;
    }
    for (auto& r : conn->query("SELECT * FROM cty_prefix")) {
        CtyPrefix p{r["prefix"], r["exact"] == "1" ? 1 : 0, r["entity"], r["cqz"], r["ituz"], r["cont"]};
        (p.exact ? exact_ : prefix_)[p.prefix] = p;
    }
    max_len_ = 0;
    for (auto& kv : prefix_) max_len_ = std::max(max_len_, kv.first.size());
}
const CtyPrefix* CountryResolver::longest(const Str& s) const {
    for (size_t i = std::min(s.size(), max_len_); i > 0; i--) {
        auto it = prefix_.find(s.substr(0, i));
        if (it != prefix_.end()) return &it->second;
    }
    return nullptr;
}
std::optional<CountryHit> CountryResolver::result(const CtyPrefix& hit) const {
    auto it = entities_.find(hit.entity);
    if (it == entities_.end()) return std::nullopt;
    auto& e = it->second;
    CountryHit h;
    h.country = e.name; h.dxcc = e.dxcc;
    h.cont = hit.cont.empty() ? e.cont : hit.cont;
    h.cqz = hit.cqz.empty() ? e.cqz : hit.cqz;
    h.ituz = hit.ituz.empty() ? e.ituz : hit.ituz;
    h.lat = e.lat; h.lon = e.lon; h.gmt = e.gmt; h.prefix = e.prefix;
    return h;
}

std::optional<CountryHit> CountryResolver::resolve(const Str& call) const {
    Str c = u::upper(u::trim(call));
    if (c.empty() || entities_.empty()) return std::nullopt;
    auto ex = exact_.find(c);
    if (ex != exact_.end()) return result(ex->second);
    StrVec raw = u::split(c, '/', true), parts;
    for (size_t i = 0; i < raw.size(); i++) if (i == 0 || !PORTABLE_SUFFIXES.count(raw[i])) parts.push_back(raw[i]);
    if (parts.empty()) return std::nullopt;
    Str key, prefix, home;
    if (parts.size() == 1) key = parts[0];
    else if (split_prefix(c, prefix, home)) key = prefix;   // before the list of single calls: that has the home call
    else {
        Str a = parts[0], b = parts[1];
        if (b.size() == 1 && isdigit((unsigned char)b[0])) {
            static const std::regex re("^(.*?)(\\d+)([A-Z]+)$");
            std::smatch m;
            key = std::regex_match(a, m, re) ? Str(m[1]) + b + Str(m[3]) : a;
        } else {
            for (auto& p : {a, b}) {
                auto e = exact_.find(p);
                if (e != exact_.end()) return result(e->second);
            }
            key = a.size() < b.size() ? a : b;   // W1ABC/KH6 -> KH6 ; VE3/W1ABC -> VE3
        }
    }
    auto e = exact_.find(key);
    if (e != exact_.end()) return result(e->second);
    const CtyPrefix* hit = longest(key);
    return hit ? result(*hit) : std::nullopt;
}

// ---------- POTA parks ----------
static const char* PARKS_TABLE = "CREATE TABLE IF NOT EXISTS pota_parks (ref TEXT PRIMARY KEY, grid TEXT, name TEXT, regions INTEGER);"
                                 "DROP TABLE IF EXISTS pota_park;";
static ParkInfo park_row(const Row& r) {
    ParkInfo p;
    p.ok = true;
    p.ref = u::get(r, "ref");
    p.grid = u::get(r, "grid");
    p.name = u::get(r, "name");
    p.regions = (int)u::to_int(u::get(r, "regions")).value_or(1);
    return p;
}
static Str park_grid(const Str& grid, std::optional<double> lat, std::optional<double> lon) {
    Str g = grid;
    if (!grid_to_latlon(g) && lat && lon) g = latlon_to_grid(*lat, *lon);
    if (g.size() < 4 || !grid_to_latlon(g)) return "";
    return u::upper(g.substr(0, 4)) + u::lower(g.substr(4, 2));
}
static int region_count(const Str& loc) { return (int)std::max<size_t>(1, u::split(loc, ',', true).size()); }

Str first_pota_park(const Str& field) {
    Str s = u::upper(field);
    for (char& c : s) if (c == ';' || c == ' ' || c == '\t') c = ',';
    for (Str p : u::split(s, ',', true)) {
        p = p.substr(0, p.find('@'));   // US-1234@US-MI
        size_t d = p.find('-');
        if (d == Str::npos || d < 1 || d > 4) continue;
        Str pre = p.substr(0, d), num = p.substr(d + 1);
        if (num.size() < 4 || num.size() > 5 || !u::is_digits(num)) continue;
        if (!std::all_of(pre.begin(), pre.end(), [](unsigned char c) { return isalnum(c); })) continue;
        if (pre == "K") pre = "US";          // POTA renumbered these in 2024
        else if (pre == "VE") pre = "CA";
        return pre + "-" + num;
    }
    return "";
}
ParkInfo pota_park(CallbookDB& cb, const Str& ref) {
    auto db = cb.connect();
    db->exec(PARKS_TABLE);
    if (auto r = db->one("SELECT * FROM pota_parks WHERE ref=?", {ref})) return park_row(*r);
    ParkInfo p;
    p.ref = ref;
    HttpResult h = http_get("https://api.pota.app/park/" + u::url_encode(ref), 8000);
    if (!h.ok()) { p.error = h.error.empty() ? "no answer from pota.app" : h.error; return p; }
    bool ok = false;
    const Json j = Json::parse(h.body, &ok);
    if (!ok || u::upper(j["reference"].str()) != ref) { p.error = "not a known POTA park"; return p; }
    auto num = [&](const char* k) { return j[k].t == Json::Num ? std::optional<double>(j[k].n) : std::nullopt; };
    p.grid = park_grid(j["grid6"].str(), num("latitude"), num("longitude"));
    if (p.grid.empty()) { p.error = "pota.app has no location for it"; return p; }
    p.name = j["name"].str();
    Str type = j["parktypeDesc"].str();   // "Ortonville" + "State Recreation Area"
    if (!type.empty() && !u::icontains(p.name, type)) p.name += " " + type;
    p.regions = region_count(j["locationDesc"].str());
    p.ok = true;
    db->run("INSERT OR REPLACE INTO pota_parks (ref, grid, name, regions) VALUES (?,?,?,?)", {ref, p.grid, p.name, p.regions});
    return p;
}
ParkInfo named_place(CallbookDB& cb, const Str& key) {
    ParkInfo p;
    p.ref = key;
    size_t bar = key.find('|');
    auto db = cb.connect();
    db->exec("CREATE TABLE IF NOT EXISTS place_name (key TEXT PRIMARY KEY, name TEXT)");
    if (auto r = db->one("SELECT name FROM place_name WHERE key=?", {key})) {
        p.name = u::get(*r, "name");
        p.ok = true;
        return p;
    }
    HttpResult h = http_get("https://spothole.app/api/v3/lookup/activityref?activity=" + key.substr(0, bar) + "&id=" +
                            u::url_encode(key.substr(bar + 1)), 8000);
    if (!h.ok()) { p.error = h.error.empty() ? "no answer" : h.error; return p; }
    bool ok = false;
    const Json j = Json::parse(h.body, &ok);
    p.name = u::trim(j["name"].str());
    if (!ok || p.name.empty()) { p.error = "name not found"; return p; }
    p.ok = true;
    db->run("INSERT OR REPLACE INTO place_name (key, name) VALUES (?,?)", {key, p.name});
    return p;
}
void refresh_pota_parks(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel) {
    int64_t now = u::to_epoch(u::utc_now());
    if (now - u::to_int(u::get(cb.get_meta(), "pota_parks_epoch")).value_or(0) >= 30 * 86400) update_pota_parks(cb, status, progress, cancel);
    if (status) status("Comparing grids...");
}
long long update_pota_parks(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel) {
    if (!status) status = [](const Str&) {};
    auto conn = cb.connect();
    conn->exec(PARKS_TABLE);
    long long count = 0;
    status("Downloading the list of POTA parks (about 10 MB)...");
    Str path = u::path_join(downloads_dir(), "all_parks_ext.csv"), raw;
    download(download_url("pota_parks"), path, progress, cancel);
    if (!u::read_file(path, raw)) throw std::runtime_error("Cannot read " + path);
    status("Reading the list...");
    StrVec lines = u::split(raw, '\n', true);
    if (lines.size() < 50000) throw std::runtime_error("The park list looks incomplete - not used");
    std::map<Str, size_t> col;
    StrVec head = u::csv_parse_line(lines[0]);
    for (size_t i = 0; i < head.size(); i++) col[head[i]] = i;
    for (auto k : {"reference", "name", "locationDesc", "latitude", "longitude", "grid"})
        if (!col.count(k)) throw std::runtime_error("The park list has changed its layout - not used");
    {
        Tx tx(*conn);
        conn->exec("DELETE FROM pota_parks");
        Stmt st(*conn, "INSERT OR REPLACE INTO pota_parks (ref, grid, name, regions) VALUES (?,?,?,?)");
        for (size_t i = 1; i < lines.size(); i++) {
            if (cancel && *cancel) throw Cancelled();
            StrVec f = u::csv_parse_line(lines[i]);
            if (f.size() < head.size()) continue;
            Str g = park_grid(f[col["grid"]], u::to_double(f[col["latitude"]]), u::to_double(f[col["longitude"]]));
            if (g.empty()) continue;
            st.bind({u::upper(f[col["reference"]]), g, f[col["name"]], region_count(f[col["locationDesc"]])});
            st.step();
            st.reset();
        }
        count = u::to_int(conn->scalar("SELECT COUNT(*) FROM pota_parks", {}, "0")).value_or(0);
        set_meta(*conn, "pota_parks_epoch", std::to_string(u::to_epoch(u::utc_now())));
        set_meta(*conn, "pota_parks_updated", now_str());
        set_meta(*conn, "pota_parks_count", std::to_string(count));
        tx.commit();
    }
    u::remove_file(path);
    status("POTA park list updated: " + u::commas(count) + " parks");
    return count;
}
std::map<Str, ParkInfo> all_pota_parks(CallbookDB& cb) {
    std::map<Str, ParkInfo> m;
    auto conn = cb.connect();
    for (auto& r : conn->query("SELECT * FROM pota_parks")) m[u::get(r, "ref")] = park_row(r);
    return m;
}

// ---------- WWFF areas ----------
void refresh_wwff(CallbookDB& cb, StatusFn status, ProgressFn progress, std::atomic<bool>* cancel) {
    if (!status) status = [](const Str&) {};
    if (u::to_epoch(u::utc_now()) - u::to_int(u::get(cb.get_meta(), "wwff_epoch")).value_or(0) < 30 * 86400) return;
    auto conn = cb.connect();
    conn->exec("CREATE TABLE IF NOT EXISTS wwff_areas (ref TEXT PRIMARY KEY, name TEXT, lat REAL, lon REAL, valid_from TEXT, valid_to TEXT)");
    status("Downloading the WWFF directory (about 25 MB)...");
    Str path = u::path_join(downloads_dir(), "wwff_directory.csv"), raw;
    download(download_url("wwff"), path, progress, cancel);
    if (!u::read_file(path, raw)) throw std::runtime_error("Cannot read " + path);
    status("Reading the directory...");
    StrVec lines = u::split(raw, '\n', true);
    if (lines.size() < 30000) throw std::runtime_error("The WWFF directory looks incomplete - not used");
    std::map<Str, size_t> col;
    StrVec head = u::csv_parse_line(u::trim(lines[0]));
    for (size_t i = 0; i < head.size(); i++) col[head[i]] = i;
    size_t need = 0;
    for (auto k : {"reference", "status", "name", "notes", "latitude", "longitude", "validFrom", "validTo"}) {
        if (!col.count(k)) throw std::runtime_error("The WWFF directory has changed its layout - not used");
        need = std::max(need, col[k]);
    }
    auto day = [](const Str& s) { Str d = u::replace_all(s, "-", ""); return d.size() == 8 && d.substr(0, 4) != "0000" ? d : Str(); };
    {
        Tx tx(*conn);
        conn->exec("DELETE FROM wwff_areas");
        Stmt st(*conn, "INSERT OR REPLACE INTO wwff_areas VALUES (?,?,?,?,?,?)");
        for (size_t i = 1; i < lines.size(); i++) {
            if (cancel && *cancel) throw Cancelled();
            StrVec f = u::csv_parse_line(lines[i]);
            if (f.size() <= need || f[col["status"]] != "active") continue;
            auto lat = u::to_double(f[col["latitude"]]), lon = u::to_double(f[col["longitude"]]);
            if (!lat || !lon || (*lat == 0 && *lon == 0)) continue;
            Str name = f[col["name"]], kind = f[col["notes"]];   // "Acadia" + "National Park"
            if (kind.size() > 3 && kind.size() < 40 && !u::icontains(name, kind)) name += " " + kind;
            st.bind({u::upper(f[col["reference"]]), name, *lat, *lon, day(f[col["validFrom"]]), day(f[col["validTo"]])});
            st.step();
            st.reset();
        }
        const long long n = u::to_int(conn->scalar("SELECT COUNT(*) FROM wwff_areas", {}, "0")).value_or(0);
        if (n < 20000) throw std::runtime_error("The WWFF directory looks incomplete - not used");
        set_meta(*conn, "wwff_epoch", std::to_string(u::to_epoch(u::utc_now())));
        tx.commit();
    }
    u::remove_file(path);
}
std::vector<WwffArea> all_wwff(CallbookDB& cb) {
    std::vector<WwffArea> v;
    auto conn = cb.connect();
    for (auto& r : conn->query("SELECT * FROM wwff_areas"))
        v.push_back({u::get(r, "ref"), u::get(r, "name"), u::get(r, "valid_from"), u::get(r, "valid_to"),
                     u::to_double(u::get(r, "lat")).value_or(0), u::to_double(u::get(r, "lon")).value_or(0)});
    return v;
}

// ---------- the automatic update ----------
DataSchedule data_schedule(const Settings& s) {
    DataSchedule d;
    d.every = u::get(s, "data_every");
    if (d.every.empty()) d.every = u::get(s, "fcc_weekly", "1") == "1" ? "weekly" : "never";   // up to 1.63: every Monday, on or off
    d.day = (int)u::to_int(u::get(s, "data_day", "0")).value_or(0);
    if (d.day < 0 || d.day > 6) d.day = 0;
    return d;
}
Str data_due_before(const DataSchedule& d, int year, int month, int day) {
    if (d.every != "daily" && d.every != "weekly" && d.every != "2weeks" && d.every != "monthly") return "";
    SYSTEMTIME lt{};   // 00:00 local time
    lt.wYear = (WORD)year; lt.wMonth = (WORD)month; lt.wDay = (WORD)(d.every == "monthly" ? 1 : day);
    FILETIME ft;
    if (!SystemTimeToFileTime(&lt, &ft)) return "";
    FileTimeToSystemTime(&ft, &lt);   // fills in the day of the week
    ULARGE_INTEGER x{{ft.dwLowDateTime, ft.dwHighDateTime}};
    int back = 0;
    if (d.every == "weekly" || d.every == "2weeks") back = ((lt.wDayOfWeek + 6) % 7 - d.day + 7) % 7;   // to the last such day
    if (d.every == "2weeks") back += 7;   // updated on the one before: still good
    x.QuadPart -= (ULONGLONG)back * 864000000000ULL;
    ft = {x.LowPart, x.HighPart};
    SYSTEMTIME local, utc;
    FileTimeToSystemTime(&ft, &local);
    TzSpecificLocalTimeToSystemTime(nullptr, &local, &utc);
    return u::fmt("%04d-%02d-%02d %02d:%02d", utc.wYear, utc.wMonth, utc.wDay, utc.wHour, utc.wMinute);
}
