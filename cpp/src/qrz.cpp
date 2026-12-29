#include "qrz.h"
#include "net.h"
#include "bands.h"
#include <cmath>
#include <algorithm>

static const char* XML_URL = "https://xmldata.qrz.com/xml/current/";
static const char* LOGBOOK_URL = "https://logbook.qrz.com/api";
static const Str AGENT = Str(APP_NAME) + "-" + APP_VERSION;

static Str http(const Str& url, const std::vector<std::pair<Str, Str>>& data) {
    auto r = http_post_form(url, data, 20000);
    if (r.status == 0) throw QRZError(r.error);
    if (!r.ok()) throw QRZError(u::fmt("HTTP %d from QRZ", r.status));
    return r.body;
}

// Inner text of the first <tag ...>...</tag> (namespace prefixes ignored).
static std::optional<Str> xml_block(const Str& text, const Str& tag) {
    size_t pos = 0;
    while ((pos = text.find('<', pos)) != Str::npos) {
        size_t e = pos + 1;
        while (e < text.size() && (isalnum((unsigned char)text[e]) || text[e] == ':' || text[e] == '_')) e++;
        Str name = text.substr(pos + 1, e - pos - 1);
        size_t colon = name.find(':');
        if (colon != Str::npos) name = name.substr(colon + 1);
        if (name == tag) {
            size_t gt = text.find('>', e);
            if (gt == Str::npos) return std::nullopt;
            if (text[gt - 1] == '/') return Str();
            size_t close = text.find("</", gt);
            while (close != Str::npos) {
                size_t ce = text.find('>', close);
                Str cn = text.substr(close + 2, ce - close - 2);
                size_t cc = cn.find(':');
                if (cc != Str::npos) cn = cn.substr(cc + 1);
                if (u::trim(cn) == tag) return text.substr(gt + 1, close - gt - 1);
                close = text.find("</", close + 2);
            }
            return std::nullopt;
        }
        pos = e;
    }
    return std::nullopt;
}
static std::map<Str, Str> xml_children(const Str& inner) {
    std::map<Str, Str> out;
    size_t pos = 0;
    while ((pos = inner.find('<', pos)) != Str::npos) {
        if (pos + 1 < inner.size() && (inner[pos + 1] == '/' || inner[pos + 1] == '?' || inner[pos + 1] == '!')) { pos++; continue; }
        size_t e = pos + 1;
        while (e < inner.size() && (isalnum((unsigned char)inner[e]) || inner[e] == ':' || inner[e] == '_')) e++;
        Str name = inner.substr(pos + 1, e - pos - 1);
        size_t gt = inner.find('>', e);
        if (gt == Str::npos) break;
        size_t colon = name.find(':');
        Str key = colon == Str::npos ? name : name.substr(colon + 1);
        if (inner[gt - 1] == '/') { out[key] = ""; pos = gt + 1; continue; }
        size_t close = inner.find("</" + name, gt);
        if (close == Str::npos) break;
        out[key] = u::trim(u::xml_unescape(inner.substr(gt + 1, close - gt - 1)));
        pos = inner.find('>', close);
        if (pos == Str::npos) break;
    }
    return out;
}
static void parse(const Str& text, std::map<Str, Str>& session, std::map<Str, Str>& callsign) {
    auto s = xml_block(text, "Session");
    if (s) session = xml_children(*s);
    auto c = xml_block(text, "Callsign");
    if (c) callsign = xml_children(*c);
}

Row QRZLookup::login() {
    Str text = http(XML_URL, {{"username", user_}, {"password", pass_}, {"agent", AGENT}});
    std::map<Str, Str> session, cs;
    parse(text, session, cs);
    if (session["Key"].empty()) throw QRZError(session["Error"].empty() ? "QRZ login failed" : session["Error"]);
    key_ = session["Key"];
    info = session;
    return session;
}

static Row to_qso(std::map<Str, Str>& cs) {
    Str first = cs["fname"], last = cs["name"], nick = cs["nickname"];
    Row q;
    q["call"] = u::upper(cs["call"]);
    q["name"] = u::trim(nick.empty() ? first + " " + last : nick);
    q["fullname"] = u::trim(first + " " + last);
    StrVec addr;
    for (auto k : {"addr1", "addr2", "state", "zip"}) if (!cs[k].empty()) addr.push_back(cs[k]);
    q["address"] = u::join(addr, ", ");
    q["qth"] = cs["addr2"];
    q["street"] = cs["addr1"];
    q["zip"] = cs["zip"];
    q["state"] = cs["state"];
    q["cnty"] = cs["county"];
    q["country"] = cs["country"].empty() ? cs["land"] : cs["country"];
    q["dxcc"] = cs["dxcc"];
    q["gridsquare"] = cs["grid"];
    q["lat"] = cs["lat"];
    q["lon"] = cs["lon"];
    q["cqz"] = cs["cqzone"];
    q["ituz"] = cs["ituzone"];
    q["iota"] = cs["iota"];
    q["email"] = cs["email"];
    q["qsl_via"] = cs["qslmgr"];
    q["license_class"] = cs["class"];
    q["expires"] = cs["expdate"];
    q["lotw"] = cs["lotw"];
    q["eqsl"] = cs["eqsl"];
    q["geoloc"] = cs["geoloc"];   // how the position is known: user, geocode, grid, zip, state, dxcc or none
    q["image"] = cs["image"];
    q["source"] = "QRZ.com";
    Row out;
    for (auto& kv : q) if (!kv.second.empty()) out[kv.first] = kv.second;
    return out;
}

std::optional<Row> QRZLookup::lookup(const Str& call) {
    std::lock_guard<std::mutex> g(lock_);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (key_.empty()) login();
        Str text = http(XML_URL, {{"s", key_}, {"callsign", call}});
        std::map<Str, Str> session, cs;
        parse(text, session, cs);
        Str err = session["Error"];
        if (session["Key"].empty() || u::icontains(err, "session") || u::icontains(err, "timeout")) {
            key_.clear();
            if (attempt == 0) continue;
        }
        if (!cs.empty()) return to_qso(cs);
        if (!err.empty()) {
            if (u::icontains(err, "not found")) return std::nullopt;
            throw QRZError(err);
        }
        return std::nullopt;
    }
    return std::nullopt;
}

// ---------- Logbook API ----------
static Str html_unescape(const Str& s) {
    Str o = u::xml_unescape(s);
    // numeric entities
    Str r;
    for (size_t i = 0; i < o.size(); i++) {
        if (o[i] == '&' && i + 2 < o.size() && o[i + 1] == '#') {
            size_t semi = o.find(';', i);
            if (semi != Str::npos && semi - i < 10) {
                Str num = o.substr(i + 2, semi - i - 2);
                long cp = (!num.empty() && (num[0] == 'x' || num[0] == 'X')) ? strtol(num.c_str() + 1, nullptr, 16) : strtol(num.c_str(), nullptr, 10);
                if (cp > 0 && cp < 0x80) { r += (char)cp; i = semi; continue; }
                if (cp >= 0x80 && cp < 0x800) { r += (char)(0xC0 | (cp >> 6)); r += (char)(0x80 | (cp & 0x3F)); i = semi; continue; }
            }
        }
        r += o[i];
    }
    return r;
}

std::map<Str, Str> QRZLogbook::call(std::vector<std::pair<Str, Str>> data) {
    if (key_.empty()) throw QRZError("No QRZ Logbook API key set (Settings > Online Data)");
    data.push_back({"KEY", key_});
    Str text = http(LOGBOOK_URL, data);
    std::map<Str, Str> result;
    size_t a = text.find("ADIF=");
    if (a != Str::npos) {
        Str pre = text.substr(0, a), adif = text.substr(a + 5);
        if (u::contains(u::upper(adif.substr(0, 200)), "%3C")) adif = u::url_decode(adif, true);
        result["ADIF"] = html_unescape(adif);
        text = pre;
    }
    for (auto& part : u::split(text, '&', true)) {
        size_t eq = part.find('=');
        if (eq == Str::npos) continue;
        result[u::url_decode(part.substr(0, eq))] = u::url_decode(part.substr(eq + 1));
    }
    return result;
}
std::map<Str, Str> QRZLogbook::status() {
    auto r = call({{"ACTION", "STATUS"}});
    if (r["RESULT"] != "OK") throw QRZError(r["REASON"].empty() ? "QRZ Logbook status failed" : r["REASON"]);
    return r;
}
Str qrz_adif(const Row& qso) {
    Row q;
    for (auto& kv : qso) if (!u::starts(kv.first, "qrz") && kv.first != "notes") q[kv.first] = kv.second;   // the notes are private
    return qso_to_adif(q, true);
}
std::pair<Str, Str> QRZLogbook::upload(const Row& qso, bool replace) {
    std::vector<std::pair<Str, Str>> data = {{"ACTION", "INSERT"}, {"ADIF", qrz_adif(qso)}};
    if (replace) data.push_back({"OPTION", "REPLACE"});
    auto r = call(data);
    Str res = r["RESULT"];
    if (res == "OK" || res == "REPLACE") return {"OK", r["LOGID"]};
    Str reason = r["REASON"].empty() ? (res.empty() ? "unknown error" : res) : r["REASON"];
    if (u::icontains(reason, "duplicate")) return {"DUPE", r["LOGID"]};
    return {"FAIL", reason};
}
std::vector<Row> QRZLogbook::fetch_all(std::function<void(int)> progress, int page) {
    std::vector<Row> out;
    long long after = 0;
    for (;;) {
        auto r = call({{"ACTION", "FETCH"}, {"OPTION", u::fmt("MAX:%d,AFTERLOGID:%lld", page, after)}});
        if (r["RESULT"] != "OK") {
            if (!out.empty() || r["COUNT"] == "0") break;
            throw QRZError(r["REASON"].empty() ? "QRZ Logbook fetch failed" : r["REASON"]);
        }
        auto recs = r["ADIF"].empty() ? std::vector<AdifRecord>() : parse_adif(r["ADIF"]);
        if (recs.empty()) break;
        long long max_id = after;
        for (auto& rec : recs) {
            Row q = record_to_qso(rec);
            auto it = rec.find("APP_QRZLOG_LOGID");
            if (it != rec.end() && !it->second.empty()) {
                q["qrz_logid"] = it->second;
                if (auto v = u::to_int(it->second)) max_id = std::max(max_id, *v);
            }
            q["qrzcom_qso_upload_status"] = "Y";
            out.push_back(q);
        }
        if (progress) progress((int)out.size());
        if ((int)recs.size() < page || max_id == after) break;
        after = max_id;
    }
    return out;
}

// ---------- combined lookup ----------
static const std::map<Str, std::pair<double, double>> REGION_CENTROIDS = {
    {"AL", {32.8, -86.8}}, {"AK", {61.4, -152.3}}, {"AZ", {34.2, -111.7}}, {"AR", {34.9, -92.4}},
    {"CA", {37.2, -119.5}}, {"CO", {39.0, -105.5}}, {"CT", {41.6, -72.7}}, {"DE", {39.0, -75.5}},
    {"DC", {38.9, -77.0}}, {"FL", {28.6, -82.4}}, {"GA", {32.7, -83.4}}, {"HI", {20.8, -156.3}},
    {"ID", {44.4, -114.6}}, {"IL", {40.0, -89.2}}, {"IN", {39.9, -86.3}}, {"IA", {42.1, -93.5}},
    {"KS", {38.5, -98.4}}, {"KY", {37.5, -85.3}}, {"LA", {31.1, -92.0}}, {"ME", {45.4, -69.2}},
    {"MD", {39.0, -76.8}}, {"MA", {42.3, -71.8}}, {"MI", {44.3, -85.4}}, {"MN", {46.3, -94.3}},
    {"MS", {32.7, -89.7}}, {"MO", {38.4, -92.5}}, {"MT", {47.0, -109.6}}, {"NE", {41.5, -99.8}},
    {"NV", {39.3, -116.6}}, {"NH", {43.7, -71.6}}, {"NJ", {40.2, -74.7}}, {"NM", {34.4, -106.1}},
    {"NY", {42.9, -75.5}}, {"NC", {35.6, -79.4}}, {"ND", {47.5, -100.5}}, {"OH", {40.3, -82.8}},
    {"OK", {35.6, -97.5}}, {"OR", {43.9, -120.6}}, {"PA", {40.9, -77.8}}, {"RI", {41.7, -71.5}},
    {"SC", {33.9, -80.9}}, {"SD", {44.4, -100.2}}, {"TN", {35.9, -86.4}}, {"TX", {31.5, -99.3}},
    {"UT", {39.3, -111.7}}, {"VT", {44.1, -72.7}}, {"VA", {37.5, -78.9}}, {"WA", {47.4, -120.5}},
    {"WV", {38.6, -80.6}}, {"WI", {44.6, -89.9}}, {"WY", {43.0, -107.5}}, {"PR", {18.2, -66.5}},
    {"VI", {18.0, -64.8}}, {"GU", {13.4, 144.8}}, {"AS", {-14.3, -170.7}}, {"MP", {15.2, 145.7}},
    {"AB", {54.5, -114.5}}, {"BC", {53.7, -124.0}}, {"MB", {54.9, -97.0}}, {"NB", {46.5, -66.4}},
    {"NL", {52.0, -57.5}}, {"NS", {45.0, -63.0}}, {"NT", {64.8, -119.0}}, {"NU", {66.0, -95.0}},
    {"ON", {46.0, -83.0}}, {"PE", {46.3, -63.2}}, {"QC", {50.0, -72.0}}, {"SK", {54.5, -105.7}},
    {"YT", {63.6, -135.8}}};
bool region_centroid(const Str& state, double& lat, double& lon) {
    auto it = REGION_CENTROIDS.find(state);
    if (it == REGION_CENTROIDS.end()) return false;
    lat = it->second.first; lon = it->second.second;
    return true;
}


Str num_text(double v, int decimals) {
    Str s = u::fmt("%.*f", decimals, v);
    if (s.find('.') != Str::npos) { while (s.back() == '0') s.pop_back(); if (s.back() == '.') s.pop_back(); }
    return s;
}

std::optional<Row> Lookup::offline(const Str& call) {
    auto conn = cb_.connect();
    auto r = conn->one("SELECT * FROM callbook WHERE call=?", {base_call(call)});
    if (!r) return std::nullopt;
    Row& x = *r;
    Row o;
    o["name"] = u::title(x["first"].empty() ? x["name"] : x["first"]);
    o["fullname"] = u::title(x["name"]);
    o["qth"] = u::title(x["city"]);
    o["state"] = x["state"];
    o["street"] = u::title(x["addr1"]);
    o["zip"] = x["zip"];
    StrVec addr;
    for (auto& v : {u::title(x["addr1"]), u::title(x["city"]), x["state"], x["zip"]}) if (!v.empty()) addr.push_back(v);
    o["address"] = u::join(addr, ", ");
    o["country"] = x["country"];
    o["license_class"] = x["license_class"];
    o["expires"] = x["expires"];
    o["source"] = x["source"] == "FCC" ? "FCC" : x["source"] == "ISED" ? "ISED Canada" : x["source"];
    return o;
}

// ---------- HamQTH ----------
static const char* HAMQTH_URL = "https://www.hamqth.com/xml.php";
void HamQTHLookup::login() {
    auto r = http_get(Str(HAMQTH_URL) + "?u=" + u::url_encode(user_) + "&p=" + u::url_encode(pass_), 20000);
    if (r.status == 0) throw QRZError(r.error);
    if (!r.ok()) throw QRZError(u::fmt("HTTP %d from HamQTH", r.status));
    auto s = xml_block(r.body, "session");
    auto c = s ? xml_children(*s) : std::map<Str, Str>();
    if (c["session_id"].empty()) throw QRZError(c["error"].empty() ? "HamQTH login failed" : c["error"]);
    sid_ = c["session_id"];
    sid_time_ = u::mono_seconds();
}
std::optional<Row> HamQTHLookup::lookup(const Str& call) {
    std::lock_guard<std::mutex> g(lock_);
    for (int attempt = 0; attempt < 2; attempt++) {
        if (sid_.empty() || u::mono_seconds() - sid_time_ > 50 * 60) login();
        auto r = http_get(Str(HAMQTH_URL) + "?id=" + sid_ + "&callsign=" + u::url_encode(call) + "&prg=" + APP_NAME, 20000);
        if (r.status == 0) throw QRZError(r.error);
        if (!r.ok()) throw QRZError(u::fmt("HTTP %d from HamQTH", r.status));
        if (auto sr = xml_block(r.body, "search")) {
            auto c = xml_children(*sr);
            Row q;
            Str full = c["adr_name"];
            q["call"] = u::upper(c["callsign"]);
            q["name"] = !c["nick"].empty() ? c["nick"] : u::split_ws(full).empty() ? "" : u::split_ws(full)[0];
            q["fullname"] = full;
            q["qth"] = !c["adr_city"].empty() ? c["adr_city"] : c["qth"];
            q["street"] = c["adr_street1"];
            q["zip"] = c["adr_zip"];
            q["state"] = c["us_state"];
            q["cnty"] = c["us_county"];
            q["country"] = c["country"];
            q["dxcc"] = c["adif"];
            q["cqz"] = c["cq"];
            q["ituz"] = c["itu"];
            q["cont"] = c["continent"];
            q["gridsquare"] = c["grid"];
            q["lat"] = c["latitude"];
            q["lon"] = c["longitude"];
            q["email"] = c["email"];
            q["qsl_via"] = c["qsl_via"];
            q["iota"] = c["iota"];
            StrVec addr;
            for (auto k : {"adr_street1", "adr_city", "us_state", "adr_zip"}) if (!c[k].empty()) addr.push_back(c[k]);
            q["address"] = u::join(addr, ", ");
            q["source"] = "HamQTH";
            Row out;
            for (auto& kv : q) if (!kv.second.empty()) out[kv.first] = kv.second;
            return out;
        }
        auto s = xml_block(r.body, "session");
        Str err = s ? xml_children(*s)["error"] : "";
        if (u::icontains(err, "not found")) return std::nullopt;
        if (u::icontains(err, "session")) { sid_.clear(); continue; }
        if (!err.empty()) throw QRZError(err);
        return std::nullopt;
    }
    return std::nullopt;
}

// ---------- lookup methods ----------
std::vector<LookupMethod> lookup_methods(const std::map<Str, Str>& settings) {
    static const StrVec ALL = {"qrz", "hamqth", "callbook", "log", "cty"};
    std::vector<LookupMethod> v;
    auto it = settings.find("lookup_methods");
    if (it != settings.end() && !it->second.empty()) {
        for (auto& part : u::split(it->second, ',', true)) {
            size_t eq = part.find('=');
            Str k = u::trim(part.substr(0, eq));
            if (std::find(ALL.begin(), ALL.end(), k) == ALL.end()) continue;
            bool dup = false;
            for (auto& m : v) dup |= m.key == k;
            if (!dup) v.push_back({k, eq == Str::npos || u::trim(part.substr(eq + 1)) != "0"});
        }
    } else {   // from the older settings
        auto get = [&](const char* k) { auto f = settings.find(k); return f == settings.end() ? Str() : f->second; };
        Str order = get("lookup_order");
        bool q = get("qrz_enabled") == "1" && order != "offline_only";
        if (order == "qrz_first") v = {{"qrz", q}, {"hamqth", false}, {"callbook", true}};
        else v = {{"callbook", true}, {"qrz", q}, {"hamqth", false}};
        v.push_back({"log", true});
        v.push_back({"cty", true});
    }
    for (auto& k : ALL) {   // any missing (a newer version added one): at the end, off unless free and offline
        bool have = false;
        for (auto& m : v) have |= m.key == k;
        if (!have) v.push_back({k, k == "log" || k == "cty" || k == "callbook"});
    }
    return v;
}
Str lookup_methods_text(const std::vector<LookupMethod>& v) {
    StrVec parts;
    for (auto& m : v) parts.push_back(m.key + (m.on ? "=1" : "=0"));
    return u::join(parts, ",");
}
Str lookup_method_title(const Str& key) {
    if (key == "qrz") return "QRZ.com";
    if (key == "hamqth") return "HamQTH.com";
    if (key == "callbook") return "Offline callbook (FCC USA, ISED Canada)";
    if (key == "log") return "Your log (earlier contacts with the station)";
    if (key == "cty") return "Country list (from the callsign prefix)";
    return key;
}
bool lookup_on(const std::map<Str, Str>& settings, const Str& key) {
    for (auto& m : lookup_methods(settings)) if (m.key == key) return m.on;
    return false;
}

Row Lookup::lookup(const Str& call0, const Str& my_grid, StrVec& errors) {
    const Str call = u::upper(u::trim(call0)), who_call = without_portable(call);   // the contact keeps the /P
    Row res;
    res["call"] = call;
    StrVec sources;
    std::optional<CountryHit> cty;
    bool named = false, exact = false;   // a name source answered; it gave a position
    // J6/W1ABC: the country is the prefix's, the person W1ABC. Where W1ABC lives is not where the station is
    Str prefix, home;
    const bool away = split_prefix(who_call, prefix, home);
    static const std::set<Str> PERSON = {"name", "fullname", "address", "street", "zip", "email", "license_class", "expires", "lotw", "eqsl", "image"};
    std::set<Str> failed;
    auto fill = [&](const Row& d, const Str& src) {
        bool any = false;
        for (auto& [k, v] : d) {
            if (v.empty() || k == "source" || k == "call") continue;
            Str& cur = res[k];
            if (cur.empty()) { cur = v; any = true; }
        }
        if (any || src != "cty") sources.push_back(src);
    };
    auto from_cty = [&]() {
        if (resolver_ && (cty = resolver_->resolve(call)))
            fill({{"country", cty->country}, {"dxcc", cty->dxcc}, {"cont", cty->cont}, {"cqz", cty->cqz}, {"ituz", cty->ituz},
                  {"gmt", num_text(cty->gmt, 2)}}, "cty");
    };
    auto ask = [&](const Str& key, const Str& c) {
        std::optional<Row> d;
        if (failed.count(key)) return d;
        try {
            if (key == "qrz" && qrz_) d = qrz_->lookup(c);
            else if (key == "hamqth" && hamqth_) d = hamqth_->lookup(c);
            else if (key == "callbook") d = offline(c);
        } catch (std::exception& e) { failed.insert(key); errors.push_back(lookup_method_title(key) + ": " + e.what()); }
        return d;
    };
    auto use = [&](Row& d, const Str& key) {
        exact = u::to_double(u::get(d, "lat")) && u::to_double(u::get(d, "lon"));
        if (!exact) { d.erase("lat"); d.erase("lon"); }
        fill(d, u::get(d, "source", lookup_method_title(key)));
        named = true;
    };
    if (away) {
        from_cty();
        for (auto& m : methods_) {   // some have a page of their own for the whole call, with where they are
            if (!m.on || named || (m.key != "qrz" && m.key != "hamqth")) continue;
            auto d = ask(m.key, who_call);
            if (!d || u::upper(u::get(*d, "call")) != who_call) continue;   // nothing, or the home call's page
            if (cty && !u::get(*d, "dxcc").empty() && u::get(*d, "dxcc") != cty->dxcc) continue;   // a page with the home address
            use(*d, m.key);
        }
    }
    for (auto& m : methods_) {
        if (!m.on) continue;
        if (m.key == "cty") {
            if (!away) from_cty();
            continue;
        }
        if (m.key == "log") {
            if (!from_log_) continue;
            try {
                if (auto d = from_log_(who_call)) {
                    if (away) for (auto it = d->begin(); it != d->end();) it = PERSON.count(it->first) ? std::next(it) : d->erase(it);
                    if (!away || !d->empty()) fill(*d, "your log");
                }
            } catch (std::exception&) {}
            continue;
        }
        if (named) continue;
        auto d = ask(m.key, away ? home : who_call);
        if (!d) continue;
        if (away) {
            Row who;
            for (auto& [k, v] : *d) if (PERSON.count(k)) who[k] = v;
            who["source"] = u::get(*d, "source", lookup_method_title(m.key)) + " (" + home + ")";
            *d = who;
        }
        use(*d, m.key);
    }
    // Best location: lat/lon from QRZ or HamQTH, then the grid, then the state's centre, then the country's
    static const std::set<Str> NA = {"United States", "Canada", "Alaska", "Hawaii", "Puerto Rico"};
    Str grid = u::get(res, "gridsquare");
    if (exact) res["loc_quality"] = "grid";
    else if (auto ll = grid.empty() ? std::nullopt : grid_to_latlon(grid)) {
        res["lat"] = num_text(ll->lat); res["lon"] = num_text(ll->lon);
        res["loc_quality"] = "grid";
    } else if (REGION_CENTROIDS.count(u::get(res, "state")) && NA.count(u::get(res, "country"))) {
        auto c = REGION_CENTROIDS.at(res["state"]);
        res["lat"] = num_text(c.first); res["lon"] = num_text(c.second);
        res["loc_quality"] = "state";
    } else if (cty) {
        res["lat"] = num_text(cty->lat); res["lon"] = num_text(cty->lon);
        res["loc_quality"] = "country";
    }
    auto lat = u::to_double(u::get(res, "lat")), lon = u::to_double(u::get(res, "lon"));
    if (!lat || !lon) { res.erase("lat"); res.erase("lon"); }
    else if (grid.empty() && exact) res["gridsquare"] = latlon_to_grid(*lat, *lon);
    else if (grid.empty() && away) res["gridsquare"] = latlon_to_grid(*lat, *lon).substr(0, 4);   // the middle of the country
    for (auto it = res.begin(); it != res.end();) it = it->second.empty() ? res.erase(it) : std::next(it);
    res["sources"] = u::join(sources, ",");
    add_path(res, my_grid);
    return res;
}

void add_path(Row& res, const Str& my_grid) {
    auto my = grid_to_latlon(my_grid);
    auto lat = u::to_double(u::get(res, "lat")), lon = u::to_double(u::get(res, "lon"));
    if (my && lat && lon) {
        PathInfo p = path_info(my->lat, my->lon, *lat, *lon);
        res["dist_km"] = num_text(p.dist_km, 3);
        res["sp_bearing"] = num_text(p.sp_bearing, 3);
        res["lp_bearing"] = num_text(p.lp_bearing, 3);
        res["lp_km"] = num_text(p.lp_km, 3);
        res["my_lat"] = num_text(my->lat);
        res["my_lon"] = num_text(my->lon);
    }
}
