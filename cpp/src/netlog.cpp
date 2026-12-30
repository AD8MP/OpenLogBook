// Tools > Net Logs: the stations that check in to a net. Every session is kept in data\NetLogs.db; its times are UTC there and
// shown as local time or UTC. Check-ins go into the main log only when asked for.
#include "app.h"
#include "backup.h"
#include "bands.h"
#include "util.h"
#include "pdf.h"
#include <algorithm>
#include <functional>
#include <shellapi.h>
#include <shlobj.h>
#include <set>
using namespace ui;

namespace {
// ---------- the database ----------
// what a lookup finds, kept with each check-in; name and location are the columns the user can change
const StrVec FOUND = {"fullname", "address", "street", "qth", "state", "zip", "cnty", "country", "dxcc", "cqz", "ituz", "cont", "gridsquare", "iota",
                      "qsl_via", "email", "license_class", "expires", "lat", "lon", "loc_quality", "sources"};
void upgrade(Db& d) {   // also after an older backup was restored
    d.exec("CREATE TABLE IF NOT EXISTS net_session (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, started TEXT, ended TEXT, notes TEXT);"
           "CREATE TABLE IF NOT EXISTS net_checkin (id INTEGER PRIMARY KEY AUTOINCREMENT, session_id INTEGER, call TEXT, name TEXT, location TEXT,"
           " time_in TEXT, time_out TEXT, note TEXT, freq TEXT, band TEXT, mode TEXT, logged TEXT);"
           "CREATE INDEX IF NOT EXISTS net_checkin_session ON net_checkin(session_id);");
    auto columns = [&](const Str& table) {
        std::set<Str> have;
        for (auto& r : d.query("PRAGMA table_info(" + table + ")")) have.insert(r["name"]);
        return have;
    };
    const auto in = columns("net_checkin"), of = columns("net_session");
    for (auto& k : FOUND) if (!in.count(k)) d.exec("ALTER TABLE net_checkin ADD COLUMN " + sql_quote_ident(k) + " TEXT");
    if (!in.count("traffic")) d.exec("ALTER TABLE net_checkin ADD COLUMN traffic TEXT");
    for (const Str k : {"weather", "solar", "locked", "tx_offset", "pl_tone"}) if (!of.count(k)) d.exec("ALTER TABLE net_session ADD COLUMN " + k + " TEXT");
    for (const Str k : {"freq", "mode"}) if (!of.count(k))   // 1.95.0 had them only with each check-in
        d.exec("ALTER TABLE net_session ADD COLUMN " + k + " TEXT; UPDATE net_session SET " + k + "=(SELECT c." + k +
               " FROM net_checkin c WHERE c.session_id=net_session.id AND c." + k + "<>'' ORDER BY c.id LIMIT 1);");
}
Db& db() {   // throws
    static Db d;
    if (d.is_open()) return d;
    try {
        d.open(net_logs_path(), 5000);
        upgrade(d);
    } catch (...) { d.close(); throw; }
    return d;
}

// ---------- times: "2026-12-29 14:05:00" in UTC ----------
Str stamp(int64_t t) { return u::strftime_dt(u::from_epoch(t), "%Y-%m-%d %H:%M:%S"); }
std::optional<int64_t> at(const Str& s) {
    if (s.size() < 16) return std::nullopt;
    u::DT d;
    d.year = atoi(s.substr(0, 4).c_str()); d.mon = atoi(s.substr(5, 2).c_str()); d.day = atoi(s.substr(8, 2).c_str());
    d.hour = atoi(s.substr(11, 2).c_str()); d.min = atoi(s.substr(14, 2).c_str());
    if (s.size() >= 19) d.sec = atoi(s.substr(17, 2).c_str());
    return u::to_epoch(d);
}
SYSTEMTIME sys(const u::DT& d) { return {(WORD)d.year, (WORD)d.mon, 0, (WORD)d.day, (WORD)d.hour, (WORD)d.min, (WORD)d.sec, 0}; }
u::DT dt(const SYSTEMTIME& s) { u::DT d; d.year = s.wYear; d.mon = s.wMonth; d.day = s.wDay; d.hour = s.wHour; d.min = s.wMinute; d.sec = s.wSecond; return d; }
u::DT shown_of(int64_t t, bool local) {   // with the summer time of that date
    u::DT d = u::from_epoch(t);
    SYSTEMTIME a = sys(d), b{};
    return local && SystemTimeToTzSpecificLocalTime(nullptr, &a, &b) ? dt(b) : d;
}
int64_t utc_of(const u::DT& d, bool local) {
    SYSTEMTIME a = sys(d), b{};
    return u::to_epoch(local && TzSpecificLocalTimeToSystemTime(nullptr, &a, &b) ? dt(b) : d);
}
int64_t now_utc() { return u::to_epoch(u::utc_now()); }
Str hhmm(const Str& s, bool local) { auto t = at(s); return t ? u::strftime_dt(shown_of(*t, local), "%H:%M") : Str(); }
u::DT day_time(const Str& ymd, const Str& hms) {   // 20261229, 140500
    u::DT d;
    d.year = atoi(ymd.substr(0, 4).c_str()); d.mon = atoi(ymd.substr(4, 2).c_str()); d.day = atoi(ymd.substr(6, 2).c_str());
    d.hour = atoi(hms.substr(0, 2).c_str()); d.min = atoi(hms.substr(2, 2).c_str());
    return d;
}

Str place_of(const Row& r) {   // Muncie, IN - or Leeds, England
    const Str qth = u::get(r, "qth"), st = u::get(r, "state"), c = u::get(r, "country");
    static const std::set<Str> BY_STATE = {"United States", "Canada", "Alaska", "Hawaii", "Puerto Rico"};
    StrVec v;
    if (!qth.empty()) v.push_back(qth);
    if (!st.empty() && (BY_STATE.count(c) || c.empty())) v.push_back(st);
    else if (!c.empty() && c != qth) v.push_back(c);
    return u::join(v, ", ");
}

bool is_fm(const Str& mode) { return u::upper(u::trim(mode)) == "FM"; }   // only then a net has an offset and a tone

// ---------- the net as text and as a PDF ----------
Str plain(const Str& s) {   // letters without accents; every radio mail program can read it
    const std::wstring w = u::W(s);
    std::wstring d(w.size() * 4 + 1, L'\0');
    const int n = w.empty() ? 0 : FoldStringW(MAP_COMPOSITE, w.c_str(), (int)w.size(), &d[0], (int)d.size());
    d = n > 0 ? d.substr(0, (size_t)n) : w;
    static const std::map<wchar_t, Str> SAME = {{0x2018, "'"}, {0x2019, "'"}, {0x201C, "\""}, {0x201D, "\""}, {0x2013, "-"}, {0x2014, "-"}, {0x2026, "..."}, {0xA0, " "}, {0xB0, ""},
        {0xD8, "O"}, {0xF8, "o"}, {0xC6, "AE"}, {0xE6, "ae"}, {0xDF, "ss"}, {0x141, "L"}, {0x142, "l"}, {0x110, "D"}, {0x111, "d"}, {0xD0, "D"}, {0xF0, "d"}, {0xDE, "Th"}, {0xFE, "th"}};
    Str o;
    for (wchar_t c : d) {
        if (c >= 0x300 && c <= 0x36F) continue;
        if (c == L'\t') o += ' ';
        else if (c >= 32 && c < 127) o += (char)c;
        else if (auto it = SAME.find(c); it != SAME.end()) o += it->second;
        else if (c >= 32) o += '?';
    }
    return o;
}
// lines no longer than fits() allows; a word that is too long by itself is cut
StrVec wrap(const Str& s, const std::function<bool(const Str&)>& fits) {
    StrVec out;
    Str line;
    for (Str w : u::split(s, ' ', true)) {
        if (!line.empty() && fits(line + " " + w)) { line += " " + w; continue; }
        if (!line.empty()) out.push_back(line);
        while (!fits(w)) {
            size_t n = w.size();
            while (n > 1 && (((unsigned char)w[n < w.size() ? n : 0] & 0xC0) == 0x80 || !fits(w.substr(0, n)))) n--;
            out.push_back(w.substr(0, n));
            w = w.substr(n);
        }
        line = w;
    }
    if (!line.empty()) out.push_back(line);
    return out;
}
struct Report {
    Str control, net, date, time, rig, weather, solar, notes, zone;
    int stations = 0, traffic = 0;
    std::vector<StrVec> rows;   // number, call, name, location, traffic, in, out, note
};
Report report_of(long long id, const Settings& settings, bool local) {
    Report p;
    Row s = db().one("SELECT * FROM net_session WHERE id=?", {id}).value_or(Row());
    p.control = u::upper(u::trim(u::get(settings, "station_callsign")));
    p.net = s["name"];
    p.zone = local ? "local" : "UTC";
    const auto a = at(s["started"]), b = at(s["ended"]);
    auto span = [&](bool l) { return hhmm(s["started"], l) + (b ? " to " + hhmm(s["ended"], l) : Str()) + (l ? " local" : " UTC"); };
    auto day = [&](bool l) { return u::strftime_dt(shown_of(a.value_or(0), l), "%x"); };
    p.date = day(local);
    p.time = span(local) + " (" + span(!local) + (day(local) == day(!local) ? Str() : ", " + day(!local)) + ")" + (b ? "" : ", not closed");
    if (auto f = u::to_double(s["freq"])) p.rig = freq_text(*f) + " " + freq_unit();
    p.rig = u::trim(p.rig + " " + s["mode"]);
    if (is_fm(s["mode"])) {
        if (!s["tx_offset"].empty()) p.rig += ", Offset " + s["tx_offset"];
        if (!s["pl_tone"].empty()) p.rig += ", PL Tone " + s["pl_tone"];
    }
    p.weather = s["weather"];
    p.solar = s["solar"];
    p.notes = s["notes"];
    std::set<Str> all, with;
    for (auto& r : db().query("SELECT * FROM net_checkin WHERE session_id=? ORDER BY id", {id})) {
        p.rows.push_back({std::to_string(p.rows.size() + 1), r["call"], r["name"], r["location"], r["traffic"], hhmm(r["time_in"], local), hhmm(r["time_out"], local), r["note"]});
        all.insert(r["call"]);
        if (!r["traffic"].empty() && r["traffic"] != "N") with.insert(r["call"]);
    }
    p.stations = (int)all.size();
    p.traffic = (int)with.size();
    return p;
}
Str count_of(int n, const Str& one, const Str& more) { return std::to_string(n) + " " + (n == 1 ? one : more); }
const size_t TEXT_W = 68;
Str winlink_text(const Report& p) {
    StrVec o = {"NET LOG", ""};
    auto cut = [](const Str& s, size_t n) { Str t = u::trim(s.substr(0, n)); return t + Str(n - t.size(), ' '); };
    auto lines = [&](const Str& s, const Str& in) {
        for (auto& l : wrap(plain(s), [&](const Str& t) { return t.size() + in.size() <= TEXT_W; })) o.push_back(in + l);
    };
    auto head = [&](const Str& k, const Str& v) {
        if (v.empty()) return;
        bool first = true;
        for (auto& l : wrap(plain(v), [](const Str& t) { return t.size() + 13 <= TEXT_W; })) { o.push_back(cut(first ? k + ":" : Str(), 13) + l); first = false; }
    };
    head("Net control", p.control);
    head("Net", p.net);
    head("Date", p.date);
    head("Time", p.time);
    head("Freq/Mode", p.rig);
    head("Stations", std::to_string(p.stations));
    head("Traffic", count_of(p.traffic, "station", "stations"));
    head("Weather", u::replace_all(p.weather, " / ", "/"));
    head("Solar", p.solar);
    if (!u::trim(p.notes).empty()) {
        o.insert(o.end(), {"", "NOTES"});
        for (auto& l : u::split(u::trim(u::replace_all(p.notes, "\r", "")), '\n')) { if (u::trim(l).empty()) o.push_back(""); else lines(l, ""); }
    }
    const size_t no = std::max<size_t>(4, std::to_string(p.rows.size()).size() + 1);
    o.insert(o.end(), {"", "CHECK-INS (TIMES " + u::upper(p.zone) + ")", cut("#", no) + "Call       Name           Location          Trfc In    Out", Str(TEXT_W, '-')});
    for (auto& r : p.rows) {
        o.push_back(u::trim(cut(r[0], no) + cut(plain(r[1]), 10) + " " + cut(plain(r[2]), 14) + " " + cut(plain(r[3]), 17) + " " + cut(r[4], 4) + " " + cut(r[5], 5) + " " + r[6]));
        if (!u::trim(r[7]).empty()) lines("Note: " + r[7], "    ");
    }
    o.push_back("");
    if (!p.weather.empty() || !p.solar.empty()) o.push_back("Data: " + Str(p.weather.empty() ? "" : p.solar.empty() ? "Open-Meteo.com" : "Open-Meteo.com; ") + (p.solar.empty() ? "" : "N0NBH, hamqsl.com"));
    o.push_back(p.control.empty() ? "End of net log" : "End of net log - " + p.control);
    return u::join(o, "\r\n") + "\r\n";
}
Str net_pdf(const Report& in) {
    Report r = in;
    auto safe = [](Str& s) {
        s = u::replace_all(u::replace_all(s, "{", "("), "}", ")");   // they mean a font to the writer
        Str o;
        for (wchar_t c : u::W(s)) { const Str one = u::N(std::wstring(1, c)); o += c > 0xFF && winansi(one) == "?" ? plain(one) : one; }   // no such letter in the PDF's fonts
        s = o;
    };
    for (Str* s : {&r.control, &r.net, &r.rig, &r.weather, &r.solar, &r.notes}) safe(*s);
    for (auto& row : r.rows) for (auto& c : row) safe(c);
    Pdf p;
    const double L = Pdf::M, WID = Pdf::W - 2 * Pdf::M, BOTTOM = Pdf::H - Pdf::M - 14;
    p.footer("Net log" + (r.net.empty() ? "" : " of " + r.net.substr(0, 60)) + ", " + r.date + ". Prepared with OpenLogBook " APP_VERSION ".");
    p.new_page();
    auto block = [&](const Str& s, double x, double size, int font) {
        for (auto& l : wrap(s, [&](const Str& t) { return p.width(t, size, font) <= L + WID - x; })) {
            p.need(size * 1.3);
            p.text(x, p.y + size, l, size, font);
            p.y += size * 1.3;
        }
    };
    block("Net Log" + (r.net.empty() ? Str() : ": " + r.net), L, 18, HB);
    p.y += 2;
    block("Net control station: " + (r.control.empty() ? Str("(callsign not set)") : r.control), L, 13, HB);
    p.y += 8;
    auto kv = [&](const Str& k, const Str& v) {
        if (v.empty()) return;
        p.need(14);
        p.text(L, p.y + 10, k, 10, HB);
        block(v, L + 125, 10, HV);
        p.y += 2;
    };
    kv("Date", r.date);
    kv("Time", r.time);
    kv("Frequency and mode", r.rig);
    kv("Stations", std::to_string(r.stations) + ", of which " + std::to_string(r.traffic) + " with traffic");
    kv("Weather", r.weather);
    kv("Solar", r.solar);
    auto title = [&](const Str& s) { p.need(50); p.y += 10; p.text(L, p.y + 12, s, 12, HB); p.y += 18; };
    if (!u::trim(r.notes).empty()) {
        title("Notes");
        for (auto& l : u::split(u::trim(u::replace_all(r.notes, "\r", "")), '\n')) { if (u::trim(l).empty()) p.y += 6; else block(l, L, 10, HV); }
    }
    title("Check-ins (times " + r.zone + ")");
    const double SZ = 9, LH = 11.5, NO = std::max(22.0, p.width(std::to_string(r.rows.size()), SZ, HV) + 8);   // a net of a thousand stations needs more
    const double COL[] = {NO, 68, 88, 96, 42, 36, 36, 138 - NO};
    bool heading = false;
    std::function<void(const StrVec&)> draw = [&](const StrVec& row) {
        std::vector<StrVec> cells;
        size_t most = 1, from = 0;
        for (size_t i = 0; i < 8; i++) {
            const int font = heading || i == 1 ? HB : HV;
            cells.push_back(wrap(row[i], [&](const Str& t) { return p.width(t, SZ, font) <= COL[i] - 7; }));
            most = std::max(most, cells.back().size());
        }
        while (from < most) {   // a very long note goes on, on the next page
            const int room = (int)((BOTTOM - p.y - 6) / LH);
            if (room < (int)std::min<size_t>(most - from, 4)) {
                p.new_page();
                heading = true;
                draw({"#", "Callsign", "Name", "Location", "Traffic", "Time In", "Time Out", "Note"});
                heading = false;
                continue;
            }
            const size_t n = std::min(most - from, (size_t)room);
            const double h = n * LH + 6;
            double x = L;
            if (heading) { p.color(0.89, 0.89, 0.89, true); p.rect(L, p.y, WID, h, true); }
            p.color(0, 0, 0, true);
            p.color(0.6, 0.6, 0.6, false);
            for (size_t i = 0; i < 8; i++) {
                p.rect(x, p.y, COL[i], h, false);
                for (size_t k = from; k < std::min(from + n, cells[i].size()); k++) p.text(x + 3.5, p.y + 11 + (k - from) * LH, cells[i][k], SZ, heading || i == 1 ? HB : HV);
                x += COL[i];
            }
            p.y += h;
            from += n;
        }
    };
    p.need(70);
    heading = true;
    draw({"#", "Callsign", "Name", "Location", "Traffic", "Time In", "Time Out", "Note"});
    heading = false;
    for (auto& row : r.rows) draw(row);
    if (!r.weather.empty() || !r.solar.empty()) { p.y += 6; p.need(12); p.text(L, p.y + 8, Str(r.weather.empty() ? "" : "Weather: Open-Meteo.com. ") + (r.solar.empty() ? "" : "Solar data: N0NBH, hamqsl.com."), 8); }
    return p.build();
}
Str file_name_of(const Report& p) {
    Str n = "Net Log " + p.net + " " + p.date;
    for (char& c : n) if (strchr("\\/:*?\"<>|", c) || (unsigned char)c < 32) c = '-';
    return n;
}
Str documents() {
    wchar_t docs[MAX_PATH] = L"";
    SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs);
    return u::N(docs);
}

class TextWindow : public Window {   // File > Text for Winlink
public:
    TextWindow(Window* owner, const Str& t, const Str& name) {
        create("Text for Winlink", 680, 640, owner, true, true, 480, 320);
        root.margin = S(10);
        root.vgap = S(8);
        root.col_weight(0, 1);
        root.row_weight(0, 1);
        text_ = memo(t, false, f_mono);
        SendMessageW(text_, EM_SETLIMITTEXT, 0, 0);
        root.add(text_, 0, 0, S(400), S(200), NSEW);
        Grid* b = root.add_grid(1, 0, EW);
        b->hgap = S(8);
        b->col_weight(0, 1);
        said_ = label("You can change the text before you copy it.", 0, SS_ENDELLIPSIS);
        b->add(said_, 0, 0, S(120), line_h(), EW);
        b->add(button("Copy", [this]() { copy(); }, true), 0, 1, button_w("Cancel"), button_h());
        b->add(button("Save...", [this, name]() {
            const Str path = save_file(this, "Save the net log as text", "Text|*.txt", "txt", name + ".txt", documents());
            if (path.empty()) return;
            if (u::write_file(path, text(text_))) set_text(said_, "Saved as " + u::basename(path));
            else error(this, "The file could not be written:\n" + path);
        }), 0, 2, button_w("Save..."), button_h());
        b->add(button("Close", [this]() { close(); }), 0, 3, button_w("Cancel"), button_h());
        center_on(owner);
    }
private:
    HWND text_, said_;
    void copy() {
        const std::wstring w = u::W(text(text_));
        HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (w.size() + 1) * sizeof(wchar_t));
        if (!g) return;
        memcpy(GlobalLock(g), w.c_str(), (w.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        bool ok = false;
        if (OpenClipboard(hwnd)) { EmptyClipboard(); ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr; CloseClipboard(); }
        if (!ok) GlobalFree(g);
        set_text(said_, ok ? "Copied. Paste it into a Winlink message." : "The clipboard could not be opened. Try again.");
    }
};

void delete_sessions(const std::vector<long long>& ids) {
    Tx tx(db());
    for (long long id : ids) {
        db().run("DELETE FROM net_checkin WHERE session_id=?", {id});
        db().run("DELETE FROM net_session WHERE id=?", {id});
    }
    tx.commit();
}
Str delete_question(const Str& name, const Str& day, int stations) {
    return "Delete the session of " + name + " on " + day + " with its " + count_of(stations, "station", "stations") + "?\n\nThis cannot be undone. Contacts in your main log stay.";
}

class SessionList : public Window {   // File > Open session
public:
    long long chosen = 0;
    bool deleted = false;
    SessionList(Window* owner, bool local, long long current) : local_(local), current_(current) {
        create("Net log sessions", 860, 520, owner, true, true, 560, 320);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        Grid* top = root.add_grid(0, 0, EW);
        top->hgap = S(6);
        top->col_weight(1, 1);
        top->add(label("Find:"), 0, 0, text_w("Find:"), line_h());
        find_ = edit();
        SendMessageW(find_, EM_SETCUEBANNER, TRUE, (LPARAM)L"Net, date, notes or a callsign");
        top->add(find_, 0, 1, S(300), edit_h(), EW);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) fill(); });
        list_.attach(this, listview());
        list_.columns({"Date", "Time", "Name of Net", "Stations", "Status", "Notes"}, {96, 60, 250, 70, 110, 220});
        list_.then_by[0] = 1;
        list_.on_dblclick = [this]() { open(); };
        list_.on_key = [this](int vk) { if (vk == VK_DELETE) remove(); };
        root.add(list_.hwnd, 1, 0, S(700), S(300), NSEW);
        Grid* b = root.add_grid(2, 0, EW);
        b->hgap = S(8);
        b->col_weight(1, 1);
        b->add(button("Delete...", [this]() { remove(); }), 0, 0, button_w("Delete..."), button_h());
        b->add(button("Open", [this]() { open(); }, true), 0, 2, button_w("Cancel"), button_h());
        b->add(button("Cancel", [this]() { close(); }), 0, 3, button_w("Cancel"), button_h());
        on_enter = [this]() { open(); };
        fill();
        if (list_.count()) list_.select({0});
        center_on(owner);
    }

private:
    bool local_;
    long long current_;
    HWND find_;
    ListView list_;
    void fill() {
        const Str f = "%" + u::replace_all(u::replace_all(u::replace_all(u::trim(text(find_)), "\\", "\\\\"), "%", "\\%"), "_", "\\_") + "%";
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        for (auto& r : db().query("SELECT s.*, (SELECT COUNT(DISTINCT call) FROM net_checkin c WHERE c.session_id=s.id) AS n FROM net_session s ORDER BY started DESC, id DESC")) {
            auto t = at(r["started"]);
            const u::DT d = shown_of(t.value_or(0), local_);
            const Str day = u::strftime_dt(d, "%x"), hm = u::strftime_dt(d, "%H:%M");
            if (f != "%%") {
                const Str typed = u::trim(text(find_));
                if (!u::icontains(r["name"], typed) && !u::icontains(r["notes"], typed) && !u::contains(day, typed) &&
                    db().scalar("SELECT COUNT(*) FROM net_checkin WHERE session_id=? AND call LIKE ? ESCAPE '\\'", {r["id"], f}, "0") == "0") continue;
            }
            rows.push_back({day, hm, r["name"].empty() ? "(no name)" : r["name"], r["n"], Str(r["ended"].empty() ? "Open" : "Closed") + (r["locked"].empty() ? "" : ", locked"),
                            u::replace_all(u::replace_all(r["notes"], "\r", ""), "\n", "  ")});
            ids.push_back(u::to_int(r["id"]).value_or(0));
        }
        list_.set_rows(rows, ids);
        list_.resort();
    }
    void open() {
        auto s = list_.selected_ids();
        if (s.size() != 1) { info(this, s.empty() ? "Highlight a session first." : "Highlight one session to open it."); return; }
        chosen = s[0];
        close(1);
    }
    void remove() {
        auto s = list_.selected();
        if (s.empty()) { info(this, "Highlight one or more sessions first."); return; }
        std::vector<long long> ids;
        Str which;
        for (int i : s) {
            const StrVec r = list_.row(i);
            ids.push_back(list_.id(i));
            if (ids.size() <= 10) which += "\n" + r[0] + "  " + r[1] + "  " + r[2] + ", " + count_of(u::to_int(r[3]).value_or(0), "station", "stations");
        }
        for (long long id : ids) if (db().scalar("SELECT COALESCE(locked,'') FROM net_session WHERE id=?", {id}, "") != "") {
            info(this, ids.size() == 1 ? "This session is locked. Open it and choose File > Unlock session first." : "At least one of these sessions is locked. Nothing was deleted.");
            return;
        }
        if (ids.size() > 10) which += "\nand " + std::to_string(ids.size() - 10) + " more";
        const StrVec r = list_.row(s[0]);
        if (!ask(this, ids.size() == 1 ? delete_question(r[2], r[0], (int)u::to_int(r[3]).value_or(0)) :
                       "Delete these " + std::to_string(ids.size()) + " sessions with their stations?\n" + which + "\n\nThis cannot be undone. Contacts in your main log stay.")) return;
        delete_sessions(ids);
        for (long long id : ids) if (id == current_) deleted = true;
        list_.select({});
        fill();
    }
};

class NetLog;
NetLog* g_net = nullptr;

class NetLog : public Window {
public:
    explicit NetLog(App* app) : app_(app) {
        local_ = u::get(app->settings, "netlog_time", "local") != "utc";
        create("Net Logs", 1160, 790, nullptr, true, false, 860, 600);
        root.margin = S(8);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(0, 1);
        root.row_weight(2, 1);

        Grid* s = root.add_group(group("Net Log Session"), 0, 0, EW, 2);
        s->hgap = S(8);
        s->vgap = S(2);
        s->col_weight(0, 1);
        s->add(label("Name of Net"), 0, 0, text_w("Name of Net"), line_h());
        freq_lbl_ = label("Freq (" + freq_unit() + ")");
        s->add(freq_lbl_, 0, 1, text_w("Freq (MHz) "), line_h());
        s->add(label("Mode"), 0, 2, text_w("Mode"), line_h());
        s->add(label("Date"), 0, 3, text_w("Date"), line_h());
        time_lbl_ = label("Time (local)");
        s->add(time_lbl_, 0, 4, text_w("Time (local)  "), line_h());
        name_ = combo({}, true, "", [this]() { later(); });
        s->add(name_, 1, 0, S(320), edit_h(), EW);
        freq_box_ = edit();
        s->add(freq_box_, 1, 1, edit_w(13), edit_h());
        on_command(freq_box_, [this](int code) { if (code == EN_KILLFOCUS && !filling_) take_freq(); });
        mode_ = combo(MODES(), true, "", [this]() { if (!filling_) { own_rig_ = true; show_fm(); later(); } });
        s->add(mode_, 1, 2, S(96), edit_h());
        // for FM only, beside the conditions and below Mode
        off_lbl_ = label("Offset", 0, SS_RIGHT);
        s->add(off_lbl_, 2, 1, text_w("PL Tone"), line_h(), EW, 1, 1, {0, S(3), 0, 0});
        offset_ = edit();
        s->add(offset_, 2, 2, S(96), edit_h(), W_, 1, 1, {0, S(3), 0, 0});
        pl_lbl_ = label("PL Tone", 0, SS_RIGHT);
        s->add(pl_lbl_, 3, 1, text_w("PL Tone"), line_h(), EW);
        pl_ = edit();
        s->add(pl_, 3, 2, S(96), edit_h(), W_);
        for (HWND h : {offset_, pl_}) {
            SendMessageW(h, EM_SETLIMITTEXT, 30, 0);
            on_command(h, [this](int code) { if (code == EN_CHANGE) later(); });
        }
        date_ = edit();
        s->add(date_, 1, 3, edit_w(12), edit_h());
        time_ = edit();
        s->add(time_, 1, 4, edit_w(9), edit_h());
        session_ = s;
        Grid* w = conditions_ = s->add_grid(2, 0, EW, 5, 2, {0, S(3), 0, 0});   // the conditions: only shown, never typed
        w->hgap = S(8);
        w->vgap = S(2);
        w->col_weight(1, 1);
        w->add(label("Weather", f_bold), 0, 0, text_w("Weather", f_bold), line_h(f_bold));
        weather_ = label("", nullptr, SS_ENDELLIPSIS | SS_NOPREFIX);
        w->add(weather_, 0, 1, S(300), line_h(), EW);
        w->add(label("Solar", f_bold), 1, 0, text_w("Weather", f_bold), line_h(f_bold));
        solar_ = label("", nullptr, SS_ENDELLIPSIS | SS_NOPREFIX);
        w->add(solar_, 1, 1, S(300), line_h(), EW);
        state_ = label("", f_bold, SS_ENDELLIPSIS);
        s->add(state_, 4, 1, S(330), line_h(f_bold), EW, 4, 1, {0, S(3), 0, 0});
        for (HWND h : {date_, time_}) on_command(h, [this](int code) { if (code == EN_KILLFOCUS && !filling_) take_start(); });
        s->add(label("Notes"), 4, 0, S(60), line_h(), W_, 1, 1, {0, S(3), 0, 0});
        notes_ = memo();
        SendMessageW(notes_, EM_SETLIMITTEXT, 0, 0);
        s->add(notes_, 5, 0, S(500), 8 * line_h() + S(6), EW, 5);
        on_command(notes_, [this](int code) { if (code == EN_CHANGE && !filling_) later(); });

        Grid* c = root.add_grid(1, 0, EW, 2);
        c->hgap = S(6);
        c->col_weight(4, 1);
        c->add(label("Callsign", f_bold), 0, 0, text_w("Callsign", f_bold), line_h(f_bold));
        call_ = edit("", ES_UPPERCASE, f_bold);
        c->add(call_, 0, 1, edit_w(18, f_bold), edit_h(f_bold));
        traffic_ = check("Traffic");
        c->add(traffic_, 0, 2, text_w("Traffic") + S(26), line_h() + S(4));
        c->add(label("Note"), 0, 3, text_w("Note"), line_h());
        note_ = edit();
        c->add(note_, 0, 4, S(200), edit_h(), EW);
        auto b = [&](const Str& t, std::function<void()> fn, bool big, int col) { c->add(button(t, fn, big), 0, col, button_w(t), button_h()); };
        b("Check In (Enter)", [this]() { check_in(); }, true, 5);
        b("Check Out", [this]() { check_out(); }, false, 6);
        b("Close Net", [this]() { close_net(); }, false, 7);

        list_.attach(this, listview());
        SetWindowLongPtrW(list_.hwnd, GWL_STYLE, GetWindowLongPtrW(list_.hwnd, GWL_STYLE) | WS_CLIPSIBLINGS);
        list_.columns({"#", "Callsign", "Name", "Location", "Traffic", "Time In", "Time Out", "Note"}, {36, 100, 150, 170, 60, 64, 68, 250});
        list_.on_dblclick = [this]() { edit_at(list_.click_pt); };
        list_.on_rclick = [this](int x, int y) { TrackPopupMenu(rows_menu_, TPM_RIGHTBUTTON, x, y, 0, hwnd, nullptr); };
        list_.on_key = [this](int vk) { if (vk == VK_DELETE) remove(); else if (vk == VK_F2) edit_note(); };
        list_.row_color = [this](int r) { return list_.row(r)[6].empty() ? CLR_DEFAULT : RGB(0x70, 0x70, 0x70); };
        root.add(list_.hwnd, 2, 0, S(500), S(110), NSEW);
        details_ = memo("", true);
        root.add(details_, 2, 1, S(230), S(110), NSEW);
        hint_ = label("", f_small, SS_ENDELLIPSIS);
        root.add(hint_, 3, 0, S(600), line_h(f_small) + S(2), EW, 2);
        cell_ = edit();
        ShowWindow(cell_, SW_HIDE);
        on_command(cell_, [this](int code) { if (code == EN_KILLFOCUS) end_edit(true); });

        menus();
        on_close = [this]() { flush(); return true; };
        on_destroy = [this]() { flush(); g_net = nullptr; };
        set_timer(300, [this]() { show_details(); if (GetFocus() != freq_box_) show_freq(); show_fm(); conditions(); calm_combos(); });
        destroy_later();
        // the net still open, if there is one from the last day; else an empty form
        auto last = db().one("SELECT id, started FROM net_session WHERE COALESCE(ended,'')='' ORDER BY started DESC, id DESC LIMIT 1");
        auto t = last ? at(u::get(*last, "started")) : std::nullopt;
        opened_ = u::mono_seconds();
        load(t && std::llabs(now_utc() - *t) < 86400 ? u::to_int((*last)["id"]).value_or(0) : 0);
        show();
        SetFocus(locked_ ? list_.hwnd : id_ ? call_ : name_);
    }
    void flush() {   // what is typed, into the database
        if (!hwnd || !IsWindow(list_.hwnd)) return;
        end_edit(true);
        if (save_timer_) { kill_timer(save_timer_); save_timer_ = 0; }
        take_start(true);
        take_freq(true);
        save();
    }
    void found(long long id, const Row& res, const StrVec& errors) {   // a lookup's answer, also after another session was opened
        store(id, res);
        fill();
        set_text(hint_, u::get(res, "call") + ": " + (u::get(res, "sources").empty() || u::get(res, "sources") == "cty" ? Str("not found, only the country is known") : "found in " + source_text(res)) +
                            (errors.empty() ? "" : "   (" + u::join(errors, "; ") + ")"));
    }
    static void store(long long id, const Row& res) {
        auto r = db().one("SELECT * FROM net_checkin WHERE id=?", {id});
        if (!r || (*r)["call"] != u::get(res, "call")) return;   // deleted, or another callsign since
        const Str was = place_of(*r);
        Params p;
        Str set;
        for (auto& k : FOUND) { set += sql_quote_ident(k) + "=?, "; p.push_back(u::get(res, k)); }
        p.push_back((*r)["name"].empty() ? u::get(res, "name") : (*r)["name"]);
        p.push_back((*r)["location"].empty() || (*r)["location"] == was ? place_of(res) : (*r)["location"]);
        p.push_back(id);
        db().run("UPDATE net_checkin SET " + set + "name=?, location=? WHERE id=?", p);
    }

    bool pre_translate(MSG& m) override {
        if (editing_) {
            if ((m.message == WM_LBUTTONDOWN || m.message == WM_RBUTTONDOWN || m.message == WM_NCLBUTTONDOWN || m.message == WM_MOUSEWHEEL) && m.hwnd != cell_) end_edit(true);
            else if (m.message == WM_KEYDOWN && m.hwnd == cell_) {
                if (m.wParam == VK_RETURN) { if (end_edit(true)) SetFocus(list_.hwnd); return true; }
                if (m.wParam == VK_ESCAPE) { end_edit(false); SetFocus(list_.hwnd); return true; }
                if (m.wParam == VK_TAB) {
                    const long long id = edit_id_;
                    const int col = edit_col_ + (GetKeyState(VK_SHIFT) < 0 ? -1 : 1);
                    if (end_edit(true) && col >= 1 && col <= NOTE) begin_edit(id, col);
                    return true;
                }
                return false;
            }
        }
        if (m.message != WM_KEYDOWN) return false;
        const bool ctrl = GetKeyState(VK_CONTROL) < 0;
        if (m.wParam == VK_TAB && (m.hwnd == mode_ || GetParent(m.hwnd) == mode_)) show_fm();   // FM and Tab typed quickly: on to Offset
        if (m.wParam == VK_TAB && !ctrl && m.hwnd == notes_) {   // out of the notes, not a tab in them
            if (HWND to = GetNextDlgTabItem(hwnd, notes_, GetKeyState(VK_SHIFT) < 0)) SetFocus(to);
            return true;
        }
        if (ctrl && m.wParam == 'N') { fresh(); return true; }
        if (ctrl && m.wParam == 'O') { open(); return true; }
        if (ctrl && m.wParam == 'T') { as_text(); return true; }
        if (ctrl && m.wParam == 'P') { as_pdf(); return true; }
        if (ctrl && m.wParam == 'A' && m.hwnd == list_.hwnd) { ListView_SetItemState(list_.hwnd, -1, LVIS_SELECTED, LVIS_SELECTED); return true; }
        if (m.wParam == VK_F5) { again(); return true; }
        if (m.wParam == VK_RETURN) {
            if (m.hwnd == call_ || m.hwnd == note_ || m.hwnd == traffic_) { check_in(); return true; }
            if (m.hwnd == list_.hwnd) { edit_note(); return true; }
        }
        if (m.wParam == VK_ESCAPE) {   // clears the check-in line; never closes the window
            if (m.hwnd == call_ || m.hwnd == note_ || m.hwnd == traffic_) { clear_line(); SetFocus(call_); }
            return true;
        }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_SIZE && editing_) end_edit(true);
        LRESULT r = Window::handle(msg, wp, lp);
        if (msg == WM_SIZE && IsWindow(list_.hwnd)) fit();
        return r;
    }

private:
    enum { TEXT = 90, PDF, REREAD, SCRAP, LOCK, UNLOCK, NEW = 101, OPEN, RESTORE, FOLDER, CLOSE, LEAVE, AGAIN, EDIT, DEL, SHUT, REOPEN, ALL, HIGH, LOCAL, UTC };
    enum { CALL = 1, NAME, LOCATION, TRAFFIC, TIME_IN, TIME_OUT, NOTE };   // the columns
    App* app_;
    HWND name_, freq_lbl_, freq_box_, mode_, traffic_, date_, time_, time_lbl_, state_, notes_, call_, note_, details_, hint_, cell_;
    ListView list_;
    HMENU bar_ = nullptr, rows_menu_ = nullptr;
    long long id_ = 0;            // the session, 0 while nothing of it is kept yet
    int64_t start_ = 0;
    Str ended_;
    bool local_ = true, filling_ = false, editing_ = false, own_time_ = false;
    Str now_weather_, now_solar_;   // the conditions, collected once when the window was opened
    Str wx_, sun_;                  // those of the session shown
    bool new_ = false, solar_busy_ = false;   // new_: the session was begun in this window, so it gets the ones collected
    bool locked_ = false;    // nothing of the session can be changed
    bool any_day_ = false;   // read again for a net of another day, on request
    double opened_ = 0, solar_next_ = 0;
    HWND weather_, solar_, focus_was_ = nullptr;
    bool own_rig_ = false;        // Freq and Mode follow New Contact until they are typed or the first station checks in
    Str freq_;                    // MHz
    HWND off_lbl_, offset_, pl_lbl_, pl_;   // shown while the mode is FM
    Grid *session_ = nullptr, *conditions_ = nullptr;
    int fm_ = -1;                 // -1: not laid out yet
    int save_timer_ = 0, edit_col_ = 0;
    long long edit_id_ = 0;
    Str edit_was_, details_for_;

    void menus() {
        auto add = [](HMENU m, int id, const wchar_t* t) { AppendMenuW(m, MF_STRING, id, t); };
        auto sep = [](HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
        bar_ = CreateMenu();
        HMENU f = CreatePopupMenu(), s = CreatePopupMenu(), v = CreatePopupMenu();
        add(f, NEW, L"New session\tCtrl+N");
        add(f, OPEN, L"Open session...\tCtrl+O");
        sep(f);
        add(f, SHUT, L"Close net (check out everyone)...");
        add(f, REOPEN, L"Reopen net");
        add(f, SCRAP, L"Delete session...");
        sep(f);
        add(f, LOCK, L"Lock session");
        add(f, UNLOCK, L"Unlock session");
        sep(f);
        add(f, TEXT, L"Text for Winlink...\tCtrl+T");
        add(f, PDF, L"Save as PDF...\tCtrl+P");
        sep(f);
        add(f, RESTORE, L"Restore net logs from backup...");
        sep(f);
        add(f, CLOSE, L"Close window");
        AppendMenuW(bar_, MF_POPUP, (UINT_PTR)f, L"File");
        auto rows = [&](HMENU m) {
            add(m, LEAVE, L"Check out");
            add(m, EDIT, L"Edit note\tF2");
            add(m, AGAIN, L"Look up again\tF5");
            sep(m);
            add(m, HIGH, L"Add to main log...");
            sep(m);
            add(m, DEL, L"Delete...\tDel");
        };
        rows(s);
        add(s, ALL, L"Highlight all\tCtrl+A");
        sep(s);
        add(s, REREAD, L"Reread weather and solar");
        AppendMenuW(bar_, MF_POPUP, (UINT_PTR)s, L"Stations");
        add(v, LOCAL, L"Local time");
        add(v, UTC, L"UTC");
        AppendMenuW(bar_, MF_POPUP, (UINT_PTR)v, L"Time");
        SetMenu(hwnd, bar_);
        rows_menu_ = CreatePopupMenu();
        rows(rows_menu_);
        on_menu(NEW, [this]() { fresh(); });
        on_menu(OPEN, [this]() { open(); });
        on_menu(TEXT, [this]() { as_text(); });
        on_menu(PDF, [this]() { as_pdf(); });
        on_menu(RESTORE, [this]() { restore(); });
        on_menu(CLOSE, [this]() { close(); });
        on_menu(SHUT, [this]() { close_net(); });
        on_menu(REOPEN, [this]() { reopen(); });
        on_menu(SCRAP, [this]() { scrap(); });
        on_menu(LOCK, [this]() { lock(true); });
        on_menu(UNLOCK, [this]() { lock(false); });
        on_menu(LEAVE, [this]() { check_out(); });
        on_menu(EDIT, [this]() { edit_note(); });
        on_menu(AGAIN, [this]() { again(); });
        on_menu(REREAD, [this]() { reread(); });
        on_menu(DEL, [this]() { remove(); });
        on_menu(HIGH, [this]() { to_log(); });
        on_menu(ALL, [this]() { SetFocus(list_.hwnd); ListView_SetItemState(list_.hwnd, -1, LVIS_SELECTED, LVIS_SELECTED); });
        on_menu(LOCAL, [this]() { zone(true); });
        on_menu(UTC, [this]() { zone(false); });
    }
    void zone(bool local) {
        flush();
        local_ = local;
        const Settings v = {{"netlog_time", local ? "local" : "utc"}};
        for (auto& [k, x] : v) app_->settings[k] = x;
        app_->log->set_settings(v);
        show_start();
        fill();
    }
    void show_start() {
        filling_ = true;
        const u::DT d = shown_of(start_, local_);
        set_text(date_, u::strftime_dt(d, "%x"));
        set_text(time_, u::strftime_dt(d, "%H:%M"));
        set_text(time_lbl_, local_ ? "Time (local)" : "Time (UTC)");
        CheckMenuRadioItem(bar_, LOCAL, UTC, local_ ? LOCAL : UTC, MF_BYCOMMAND);
        filling_ = false;
    }
    // The Date and Time boxes were left. quiet: something is being saved, so what cannot be read is put back without a word.
    void take_start(bool quiet = false) {
        const u::DT was = shown_of(start_, local_);
        if (text(date_) == u::strftime_dt(was, "%x") && text(time_) == u::strftime_dt(was, "%H:%M")) return;
        const Str d = parse_date(u::trim(text(date_))), t = parse_time(u::trim(text(time_)));
        if (d.empty() || t.empty()) {
            show_start();
            if (!quiet) post([]() { if (g_net) info((Window*)g_net, "The date must be " + date_hint() + " and the time HH:MM."); });
            return;
        }
        start_ = utc_of(day_time(d, t), local_);
        own_time_ = true;
        show_start();
        show_conditions();
        if (id_) save();
    }
    // The weather and solar conditions are collected once, when the window opens. What is not known yet is tried for two minutes.
    bool collecting() const { return u::mono_seconds() - opened_ < 120; }
    void conditions() {
        if (now_weather_.empty() && collecting()) now_weather_ = app_->weather_now();
        if (now_solar_.empty() && !solar_busy_ && collecting() && u::mono_seconds() >= solar_next_) {
            solar_busy_ = true;
            solar_next_ = u::mono_seconds() + 30;
            solar_now([me = hwnd](const Str& s) {
                if (!g_net || g_net->hwnd != me) return;
                g_net->solar_busy_ = false;
                if (g_net->now_solar_.empty()) g_net->now_solar_ = s;
            });
        }
        show_conditions();
    }
    bool this_day() const { return !own_time_ || std::llabs(now_utc() - start_) < 43200; }   // a net of another day had other weather
    void reread() {   // the main program's present conditions into this session; what cannot be read stays as it was
        if (locked()) return;
        flush();
        if ((!ended_.empty() || !this_day()) &&
            !ask(this, Str(this_day() ? "This net is closed." : "This net was on another day.") + " Put the present weather and solar conditions in it?")) return;
        any_day_ = true;
        const Str w = app_->weather_now();
        if (!w.empty()) now_weather_ = wx_ = w;
        set_text(hint_, "Reading the weather and solar conditions...");
        solar_now([me = hwnd, id = id_, w](const Str& s) {
            NetLog* n = g_net;
            if (!n || n->hwnd != me) return;
            if (!s.empty()) { n->now_solar_ = s; if (n->id_ == id) n->sun_ = s; }
            try { n->show_conditions(); if (n->id_) n->save(); } catch (std::exception&) {}
            set_text(n->hint_, !w.empty() && !s.empty() ? "Weather and solar conditions read again" : w.empty() && s.empty() ? "The weather and solar conditions are not available now" :
                                w.empty() ? "Solar conditions read again; the weather is not available now" : "Weather read again; the solar conditions are not available now");
        });
    }
    void show_conditions() {
        const bool today = any_day_ || this_day();
        if (new_) {
            const Str a = today ? now_weather_ : "", b = today ? now_solar_ : "";
            if (a != wx_ || b != sun_) { wx_ = a; sun_ = b; if (id_) save(); }
        }
        auto put = [&](HWND h, const Str& v, bool waiting) {
            const Str t = !v.empty() ? v : !new_ || !today ? "not recorded" : waiting ? "collecting..." : "not available";
            if (text(h) != t) set_text(h, t);
        };
        put(weather_, wx_, collecting());
        put(solar_, sun_, collecting() || solar_busy_);
    }
    void calm_combos() {   // Wine leaves the text of a combo box highlighted when the cursor has left it
        HWND f = GetFocus();
        if (f == focus_was_) return;
        focus_was_ = f;
        for (HWND c : {name_, mode_}) if (f != c && GetParent(f) != c) SendMessageW(c, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
    }
    void as_text() {
        flush();
        if (!id_) { info(this, "There is no net yet."); return; }
        const Report p = report_of(id_, app_->settings, local_);
        TextWindow(this, winlink_text(p), file_name_of(p)).run_modal();
    }
    void as_pdf() {
        flush();
        if (!id_) { info(this, "There is no net yet."); return; }
        const Report p = report_of(id_, app_->settings, local_);
        const Str path = save_file(this, "Save the net log as PDF", "PDF document|*.pdf", "pdf", file_name_of(p) + ".pdf", documents());
        if (path.empty()) return;
        if (!u::write_file(path, net_pdf(p))) { error(this, "The file could not be written. If it is open in another program, close it there first.\n" + path); return; }
        set_text(hint_, "Saved as " + path);
        if (ask(this, "Saved as " + u::basename(path) + ".\n\nOpen it now?")) ShellExecuteW(hwnd, L"open", u::W(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    void clear_line() { set_text(call_, ""); set_text(note_, ""); SendMessageW(traffic_, BM_SETCHECK, BST_UNCHECKED, 0); }
    void show_freq() {
        const Str unit = "Freq (" + freq_unit() + ")";
        if (text(freq_lbl_) != unit) set_text(freq_lbl_, unit);
        filling_ = true;
        if (!own_rig_) {
            freq_ = app_->form("freq");
            const Str m = app_->form("mode");
            if (combo_text(mode_) != m && !SendMessageW(mode_, CB_GETDROPPEDSTATE, 0, 0)) set_combo(mode_, m);
        }
        const Str t = fmt_freq(freq_);
        if (text(freq_box_) != t) set_text(freq_box_, t);
        filling_ = false;
    }
    void show_fm() {   // Offset and PL Tone come and go with the mode; what was typed in them is kept
        const int fm = is_fm(combo_text(mode_));
        if (fm == fm_ || !session_) return;
        fm_ = fm;
        const HWND f = GetFocus();
        if (!fm && (f == offset_ || f == pl_)) SetFocus(mode_);
        for (auto& it : session_->items) {
            if (it.sub == conditions_) it.cs = fm ? 1 : 5;
            for (HWND h : {off_lbl_, offset_, pl_lbl_, pl_}) if (it.hwnd == h) { it.ph = !fm ? 0 : h == offset_ || h == pl_ ? edit_h() : line_h(); ShowWindow(h, fm ? SW_SHOW : SW_HIDE); }
        }
        relayout();
        fit();
    }
    void take_freq(bool quiet = false) {   // the Freq box was left
        if (text(freq_box_) == fmt_freq(freq_)) return;
        const Str f = freq_typed(text(freq_box_), freq_);
        if (!f.empty() && u::to_double(f).value_or(0) <= 0) {
            show_freq();
            if (!quiet) post([]() { if (g_net) info((Window*)g_net, "The frequency must be a number in " + freq_unit() + "."); });
            return;
        }
        freq_ = f;
        own_rig_ = true;
        show_freq();
        if (id_) save();
    }
    void later() {   // the name or the notes changed: kept once typing pauses
        if (filling_) return;
        if (save_timer_) kill_timer(save_timer_);
        save_timer_ = after(700, [this]() { save_timer_ = 0; save(); });
    }
    Str notes() { return u::replace_all(text(notes_), "\r\n", "\n"); }
    void save(bool must = false) {
        if (locked_) return;
        const Str name = u::trim(combo_text(name_)), n = notes(), mode = u::upper(u::trim(combo_text(mode_))), off = u::trim(text(offset_)), pl = u::trim(text(pl_));
        if (!id_) {
            if (!must && name.empty() && u::trim(n).empty()) return;   // nothing to keep yet
            db().run("INSERT INTO net_session (name, started, ended, notes, freq, mode, weather, solar, tx_offset, pl_tone) VALUES (?,?,'',?,?,?,?,?,?,?)", {name, stamp(start_), n, freq_, mode, wx_, sun_, off, pl});
            id_ = db().last_id();
        } else db().run("UPDATE net_session SET name=?, started=?, notes=?, freq=?, mode=?, weather=?, solar=?, tx_offset=?, pl_tone=? WHERE id=?", {name, stamp(start_), n, freq_, mode, wx_, sun_, off, pl, id_});
        set_title("Net Logs" + (name.empty() ? Str() : " - " + name));
    }
    void load(long long id) {
        auto r = id ? db().one("SELECT * FROM net_session WHERE id=?", {id}) : std::nullopt;
        filling_ = true;
        id_ = r ? id : 0;
        start_ = r ? at((*r)["started"]).value_or(now_utc()) : now_utc();
        own_time_ = own_rig_ = (bool)r;
        freq_ = r ? (*r)["freq"] : "";
        set_combo(mode_, r ? (*r)["mode"] : "");
        set_text(offset_, r ? (*r)["tx_offset"] : "");
        set_text(pl_, r ? (*r)["pl_tone"] : "");
        ended_ = r ? (*r)["ended"] : "";
        StrVec names;
        for (auto& x : db().query("SELECT name FROM net_session WHERE COALESCE(name,'')<>'' GROUP BY name ORDER BY MAX(started) DESC LIMIT 40")) names.push_back(x["name"]);
        set_combo_values(name_, names);
        set_combo(name_, r ? (*r)["name"] : "");
        set_text(notes_, r ? u::replace_all((*r)["notes"], "\n", "\r\n") : "");
        new_ = !r;
        locked_ = r && !(*r)["locked"].empty();
        show_lock();
        any_day_ = false;
        wx_ = r ? (*r)["weather"] : "";
        sun_ = r ? (*r)["solar"] : "";
        clear_line();
        set_text(hint_, "Type a callsign and press Enter to check it in; several can be typed with commas. Double-click a cell to change it.");
        filling_ = false;
        set_title("Net Logs" + (r && !(*r)["name"].empty() ? " - " + (*r)["name"] : Str()));
        show_start();
        show_freq();
        show_fm();
        conditions();
        fill();
    }
    void fresh() {
        flush();
        load(0);
        SetFocus(name_);
    }
    bool locked() {   // says so, before anything that would change the session
        if (locked_) info(this, "This session is locked. Choose File > Unlock session to change it.");
        return locked_;
    }
    void lock(bool on) {
        flush();
        if (!id_) { info(this, "There is no session to lock yet."); return; }
        locked_ = on;
        if (on) { new_ = false; own_time_ = own_rig_ = true; clear_line(); }
        db().run("UPDATE net_session SET locked=? WHERE id=?", {on ? "Y" : "", id_});
        show_lock();
        fill();
        set_text(hint_, on ? "Session locked. File > Unlock session allows changes again." : "Session unlocked");
        SetFocus(on ? list_.hwnd : call_);
    }
    void show_lock() {
        for (HWND h : {notes_, date_, time_, freq_box_, offset_, pl_}) SendMessageW(h, EM_SETREADONLY, locked_, 0);
        for (HWND h : {name_, mode_, call_, traffic_, note_}) EnableWindow(h, !locked_);
    }
    void scrap() {   // the session shown
        if (locked()) return;
        flush();
        if (!id_) { info(this, "There is nothing to delete yet. File > Open session lists the sessions kept."); return; }
        auto r = db().one("SELECT name, started, (SELECT COUNT(DISTINCT call) FROM net_checkin c WHERE c.session_id=s.id) AS n FROM net_session s WHERE id=?", {id_});
        if (!r) return;
        if (!ask(this, delete_question((*r)["name"].empty() ? "(no name)" : (*r)["name"], u::strftime_dt(shown_of(start_, local_), "%x"), (int)u::to_int((*r)["n"]).value_or(0)))) return;
        delete_sessions({id_});
        load(0);
        set_text(hint_, "Session deleted");
        SetFocus(name_);
    }
    void open() {
        flush();
        SessionList w(this, local_, id_);
        w.run_modal();
        if (w.chosen) load(w.chosen);
        else if (w.deleted) load(0);
    }
    void fill() {
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        std::set<Str> in, all;
        auto sel = list_.selected_ids();
        int n = 0;
        if (id_) for (auto& r : db().query("SELECT id, call, name, location, traffic, time_in, time_out, note FROM net_checkin WHERE session_id=? ORDER BY id", {id_})) {
            rows.push_back({std::to_string(++n), r["call"], r["name"], r["location"], r["traffic"], hhmm(r["time_in"], local_), hhmm(r["time_out"], local_), r["note"]});
            ids.push_back(u::to_int(r["id"]).value_or(0));
            all.insert(r["call"]);
            if (r["time_out"].empty()) in.insert(r["call"]);
        }
        list_.set_rows(rows, ids);
        list_.resort();
        list_.select_ids(std::set<long long>(sel.begin(), sel.end()));
        details_for_ = "?";
        const Str count = std::to_string(all.size()) + (all.size() == 1 ? " station" : " stations");
        set_text(state_, Str(locked_ ? "Locked.  " : "") + (!ended_.empty() ? "Net closed at " + hhmm(ended_, local_) + ", " + count
                         : all.empty() ? Str() : count + ", " + std::to_string(in.size()) + " still checked in"));
        EnableMenuItem(bar_, SHUT, ended_.empty() && !locked_ ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem(bar_, REOPEN, ended_.empty() || locked_ ? MF_GRAYED : MF_ENABLED);
        EnableMenuItem(bar_, SCRAP, locked_ ? MF_GRAYED : MF_ENABLED);
        EnableMenuItem(bar_, LOCK, locked_ ? MF_GRAYED : MF_ENABLED);
        EnableMenuItem(bar_, UNLOCK, locked_ ? MF_ENABLED : MF_GRAYED);
        fit();
    }
    void fit() {   // Note takes the rest of the row
        RECT r;
        GetClientRect(list_.hwnd, &r);
        int used = 0;
        const int no = S(list_.count() < 1000 ? 36 : list_.count() < 10000 ? 44 : 52);   // room for the number of the last station
        if (no > ListView_GetColumnWidth(list_.hwnd, 0)) ListView_SetColumnWidth(list_.hwnd, 0, no);
        for (int i = 0; i < NOTE; i++) used += ListView_GetColumnWidth(list_.hwnd, i);
        const int bar = GetWindowLongW(list_.hwnd, GWL_STYLE) & WS_VSCROLL ? 0 : GetSystemMetrics(SM_CXVSCROLL);
        const int w = std::max<int>(S(120), r.right - used - bar);
        if (w != ListView_GetColumnWidth(list_.hwnd, NOTE)) ListView_SetColumnWidth(list_.hwnd, NOTE, w);
    }
    static Str source_text(const Row& r) {
        StrVec v;
        for (auto& s : u::split(u::get(r, "sources"), ',', true)) if (s != "cty") v.push_back(s);
        return u::join(v, ", ");
    }
    void show_details() {   // of the station highlighted
        auto s = list_.selected_ids();
        const Str key = s.size() == 1 ? std::to_string(s[0]) : std::to_string(s.size()) + " stations";
        if (key == details_for_) return;
        details_for_ = key;
        StrVec v;
        auto r = s.size() == 1 ? db().one("SELECT * FROM net_checkin WHERE id=?", {s[0]}) : std::nullopt;
        if (r) {
            Row& x = *r;
            auto line = [&](const Str& t, const Str& val) { if (!val.empty()) v.push_back(t.empty() ? val : t + ": " + val); };
            line("", x["call"]);
            line("", x["fullname"].empty() ? x["name"] : x["fullname"]);
            line("", x["address"]);
            line("County", x["cnty"]);
            line("Country", x["country"]);
            line("DXCC", x["dxcc"]);
            if (!x["cqz"].empty()) v.push_back("CQ " + x["cqz"] + "   ITU " + x["ituz"] + "   " + x["cont"]);
            line("Grid", x["gridsquare"]);
            line("IOTA", x["iota"]);
            line("Class", x["license_class"]);
            line("Email", x["email"]);
            line("QSL via", x["qsl_via"]);
            line("Source", source_text(x));
            if (!x["logged"].empty()) v.push_back("In your main log");
        } else v.push_back(s.empty() ? "Highlight a station to see everything found about it." : key + " highlighted");
        set_text(details_, u::join(v, "\r\n"));
    }

    // ---------- checking in and out ----------
    // Now, during the net. For a net of another day, typed in afterwards, its own start.
    int64_t moment() { const int64_t n = now_utc(); return std::llabs(n - start_) <= 86400 ? n : start_; }
    void check_in() {
        if (locked()) return;
        StrVec calls;
        for (auto& c : u::split(u::replace_all(u::replace_all(u::upper(text(call_)), ";", ","), " ", ","), ',', true)) {
            const Str t = u::trim(c);
            if (!t.empty() && std::find(calls.begin(), calls.end(), t) == calls.end()) calls.push_back(t);
        }
        if (calls.empty()) { SetFocus(call_); return; }
        StrVec odd;
        for (auto& c : calls) if (!call_valid(c)) odd.push_back(c);
        if (!odd.empty() && !ask(this, u::join(odd, ", ") + (odd.size() == 1 ? " does not look like a valid callsign." : " do not look like valid callsigns.") + " Check in anyway?")) return;
        if (!ended_.empty()) {
            if (!ask(this, "This net is closed. Reopen it to check in " + u::join(calls, ", ") + "?")) return;
            reopen();
        }
        take_start(true);
        take_freq(true);
        if (!id_ && !own_time_) { start_ = now_utc(); show_start(); }   // the net starts with its first station, unless a time was typed
        save(true);
        const Str note = u::trim(text(note_));
        const Str traffic = checked(traffic_) ? "Y" : "N";
        std::vector<std::pair<long long, Str>> added;
        std::set<long long> mark;
        StrVec here;
        for (auto& c : calls) {
            auto old = db().one("SELECT id, time_in, time_out FROM net_checkin WHERE session_id=? AND call=? ORDER BY id DESC LIMIT 1", {id_, c});
            if (old && (*old)["time_out"].empty()) {
                here.push_back(c + " is already checked in, since " + hhmm((*old)["time_in"], local_));
                mark.insert(u::to_int((*old)["id"]).value_or(0));
                continue;
            }
            if (old && !ask(this, c + " checked out at " + hhmm((*old)["time_out"], local_) + ". Check in again?")) continue;
            db().run("INSERT INTO net_checkin (session_id, call, name, location, time_in, time_out, note, traffic, logged) VALUES (?,?,'','',?,'',?,?,'')",
                     {id_, c, stamp(moment()), note, traffic});
            added.push_back({db().last_id(), c});
            mark.insert(added.back().first);
            own_rig_ = true;   // the net has begun: tuning the radio changes nothing here any more
        }
        fill();
        show_marked(mark);
        set_text(hint_, here.empty() ? added.empty() ? Str() : "Looking up " + added[0].second + "..." : u::join(here, ".  "));
        if (!added.empty()) clear_line();
        if (added.empty()) SendMessageW(call_, EM_SETSEL, 0, -1);
        SetFocus(call_);
        look_up(added);
    }
    void show_marked(const std::set<long long>& ids) {
        list_.select_ids(ids);
        for (int i = list_.count() - 1; i >= 0; i--) if (ids.count(list_.id(i))) { ListView_EnsureVisible(list_.hwnd, i, FALSE); break; }
    }
    void look_up(const std::vector<std::pair<long long, Str>>& what) {
        if (what.empty()) return;
        auto lk = app_->lookup;
        const Str grid = app_->my_grid();
        std::thread([lk, grid, what]() {
            for (auto& [id, c] : what) {
                Row res;
                StrVec e;
                try { res = lk->lookup(c, grid, e); } catch (...) {}
                if (res.empty()) continue;
                ui::post([id = id, res, e]() {
                    try { if (g_net) g_net->found(id, res, e); else NetLog::store(id, res); } catch (std::exception&) {}
                });
            }
        }).detach();
    }
    void again() {
        if (locked()) return;
        end_edit(true);
        std::vector<std::pair<long long, Str>> v;
        for (int i : list_.selected()) v.push_back({list_.id(i), list_.row(i)[1]});
        if (v.empty()) { info(this, "Highlight one or more stations first."); return; }
        set_text(hint_, "Looking up " + v[0].second + (v.size() > 1 ? " and others..." : "..."));
        look_up(v);
    }
    void check_out() {
        if (locked()) return;
        end_edit(true);
        auto s = list_.selected_ids();
        if (s.empty()) { info(this, "Highlight the stations that leave the net first."); return; }
        int n = 0;
        for (auto id : s) n += out(id, moment());
        fill();
        set_text(hint_, n == (int)s.size() ? std::to_string(n) + (n == 1 ? " station checked out" : " stations checked out")
                                           : std::to_string(n) + " checked out. The others were checked out before; double-click a time to change it.");
        SetFocus(call_);
    }
    static int out(long long id, int64_t t) {   // 1 if it was still in
        auto r = db().one("SELECT time_in, time_out FROM net_checkin WHERE id=?", {id});
        if (!r || !(*r)["time_out"].empty()) return 0;
        db().run("UPDATE net_checkin SET time_out=? WHERE id=?", {stamp(std::max(t, at((*r)["time_in"]).value_or(t))), id});
        return 1;
    }
    void close_net() {
        if (locked()) return;
        flush();
        if (!id_) { info(this, "There is no net to close yet."); return; }
        if (!ended_.empty()) { info(this, "This net is closed already."); return; }
        auto in = db().query("SELECT id FROM net_checkin WHERE session_id=? AND COALESCE(time_out,'')=''", {id_});
        const Str n = std::to_string(in.size());
        if (!ask(this, in.empty() ? Str("Close this net?") : "Close this net and check out the " + (in.size() == 1 ? Str("station") : n + " stations") + " still checked in?")) return;
        const int64_t t = moment();
        Tx tx(db());
        for (auto& r : in) out(u::to_int(r["id"]).value_or(0), t);
        ended_ = stamp(t);
        db().run("UPDATE net_session SET ended=? WHERE id=?", {ended_, id_});
        tx.commit();
        fill();
        set_text(hint_, "Net closed. File > New session starts the next one.");
    }
    void reopen() {
        if (!id_ || locked()) return;
        ended_ = "";
        db().run("UPDATE net_session SET ended='' WHERE id=?", {id_});
        fill();
    }
    void remove() {
        if (locked()) return;
        end_edit(true);
        auto s = list_.selected();
        if (s.empty()) { info(this, "Highlight one or more stations first."); return; }
        const Str what = s.size() == 1 ? list_.row(s[0])[1] : std::to_string(s.size()) + " stations";
        if (!ask(this, "Delete " + what + " from this net?\n\nThis cannot be undone. Contacts in your main log stay.")) return;
        Tx tx(db());
        for (int i : s) db().run("DELETE FROM net_checkin WHERE id=?", {list_.id(i)});
        tx.commit();
        list_.select({});
        fill();
    }

    // ---------- changing a cell ----------
    void edit_at(POINT p) {
        LVHITTESTINFO h{};
        h.pt = p;
        ListView_SubItemHitTest(list_.hwnd, &h);
        if (h.iItem >= 0 && h.iItem < list_.count()) begin_edit(list_.id(h.iItem), h.iSubItem < 1 ? NOTE : h.iSubItem);
    }
    void edit_note() {
        auto s = list_.selected_ids();
        if (s.size() == 1) begin_edit(s[0], NOTE);
        else info(this, "Highlight one station first.");
    }
    void begin_edit(long long id, int col) {
        if (locked()) return;
        end_edit(true);
        int row = -1;
        for (int i = 0; i < list_.count(); i++) if (list_.id(i) == id) row = i;
        if (row < 0) return;
        list_.select({row});
        RECT r, c;
        ListView_GetSubItemRect(list_.hwnd, row, col, LVIR_BOUNDS, &r);
        GetClientRect(list_.hwnd, &c);
        r.left = std::max(r.left, c.left);
        r.right = std::min(r.right, c.right);
        MapWindowPoints(list_.hwnd, hwnd, (POINT*)&r, 2);
        edit_id_ = id;
        edit_col_ = col;
        edit_was_ = list_.row(row)[(size_t)col];
        set_text(cell_, edit_was_);
        const int h = std::max<int>(r.bottom - r.top, edit_h());
        SetWindowPos(cell_, HWND_TOP, r.left, r.top - (h - (r.bottom - r.top)) / 2, std::max<int>(r.right - r.left, S(60)), h, SWP_SHOWWINDOW);
        editing_ = true;
        SetFocus(cell_);
        SendMessageW(cell_, EM_SETSEL, 0, -1);
    }
    bool end_edit(bool keep) {   // false: what was typed cannot be used
        if (!editing_) return true;
        editing_ = false;
        const Str v = u::trim(text(cell_)), was = edit_was_;
        ShowWindow(cell_, SW_HIDE);
        if (!keep || v == was) return true;
        auto r = db().one("SELECT * FROM net_checkin WHERE id=?", {edit_id_});
        if (!r) return true;
        auto complain = [](const Str& m) { post([m]() { if (g_net) info((Window*)g_net, m); }); return false; };   // after the click that ended it
        auto set = [&](const Str& k, const Str& x) { db().run("UPDATE net_checkin SET " + k + "=? WHERE id=?", {x, edit_id_}); };
        if (edit_col_ == CALL) {
            const Str c = u::upper(u::replace_all(v, " ", ""));
            if (c.empty() || !call_valid(c)) return complain((c.empty() ? Str("The callsign cannot be empty.") : c + " does not look like a valid callsign.") + " It was not changed.");
            if (c == (*r)["call"]) return true;
            Params p = {c};
            Str q = "UPDATE net_checkin SET call=?, name='', location='', logged=''";   // another station: everything is looked up anew
            for (auto& k : FOUND) q += ", " + sql_quote_ident(k) + "=''";
            p.push_back(edit_id_);
            db().run(q + " WHERE id=?", p);
            look_up({{edit_id_, c}});
        } else if (edit_col_ == NAME) set("name", v);
        else if (edit_col_ == LOCATION) set("location", v);
        else if (edit_col_ == TRAFFIC) {   // Y, N, or how many messages
            const Str t = u::upper(v);
            const bool number = !t.empty() && t.size() <= 4 && t.find_first_not_of("0123456789") == Str::npos;
            if (!number && !t.empty() && t != "Y" && t != "N" && t != "YES" && t != "NO") return complain("Traffic is Y, N or the number of messages. It was not changed.");
            set("traffic", number ? (atoi(t.c_str()) ? std::to_string(atoi(t.c_str())) : Str("N")) : t.empty() ? Str("N") : t.substr(0, 1));
        }
        else if (edit_col_ == NOTE) set("note", v);
        else {
            const bool in = edit_col_ == TIME_IN;
            if (v.empty() && in) return complain("Time In cannot be empty. It was not changed.");
            Str x;
            if (!v.empty()) {
                const Str t = parse_time(v);
                if (t.empty()) return complain("The time must be HH:MM. It was not changed.");
                // the day: Time In is the one nearest to the start of the net, Time Out the first after Time In
                const int64_t from = in ? start_ - 12 * 3600 : at((*r)["time_in"]).value_or(start_) / 60 * 60;
                const u::DT day = shown_of(from, local_);
                int64_t at_ = utc_of(day_time(u::strftime_dt(day, "%Y%m%d"), t), local_);
                if (at_ < from) at_ += 86400;
                x = stamp(at_);
                const Str o = (*r)["time_out"];
                if (in && !o.empty() && at(o).value_or(at_) < at_) return complain("Time In is after Time Out. It was not changed.");
            }
            set(in ? "time_in" : "time_out", x);
        }
        fill();
        return true;
    }

    // ---------- other things ----------
    void to_log() {
        end_edit(true);
        auto s = list_.selected_ids();
        if (s.empty()) { info(this, "Highlight the stations you worked first."); return; }
        std::vector<Row> v;
        StrVec had;
        for (auto id : s) {
            auto r = db().one("SELECT * FROM net_checkin WHERE id=?", {id});
            if (!r) continue;
            Row& x = *r;
            if (!x["logged"].empty()) { had.push_back(x["call"]); continue; }
            auto t = at(x["time_in"]);
            if (!t) continue;
            Row q = x;
            for (auto k : {"id", "session_id", "location", "time_in", "time_out", "note", "traffic", "logged", "zip", "street", "fullname", "license_class", "expires", "loc_quality", "sources"}) q.erase(k);
            if (x["loc_quality"] != "grid") { q.erase("lat"); q.erase("lon"); }
            q["net_id"] = x["id"];
            const Str m = u::upper(u::trim(combo_text(mode_)));   // the net's own; a 1.95.0 check-in may have one where it has none
            if (!freq_.empty()) { q["freq"] = freq_; q["band"] = freq_to_band(freq_); }
            if (!m.empty()) q["mode"] = m;
            q["qso_date"] = q["qso_date_off"] = u::strftime_dt(u::from_epoch(*t), "%Y%m%d");
            q["time_on"] = q["time_off"] = u::strftime_dt(u::from_epoch(*t), "%H%M%S");
            const Str net = u::trim(combo_text(name_));
            q["comment"] = net.empty() ? "Net" : net;
            q["notes"] = x["note"];
            v.push_back(q);
        }
        if (v.empty()) { info(this, had.empty() ? Str("Nothing to add.") : u::join(had, ", ") + (had.size() == 1 ? " is" : " are") + " in your main log already."); return; }
        for (auto& id : app_->add_net_contacts(this, v, had)) db().run("UPDATE net_checkin SET logged='Y' WHERE id=?", {id});
        details_for_ = "?";
    }
    void restore() {
        flush();
        Str dir = u::get(app_->settings, "backup_dir");
        const Str path = open_file(this, "Restore net logs from backup", "Net logs backup|*.netlogs|All files|*.*", dir.empty() ? u::data_dir() : dir);
        if (path.empty()) return;
        if (!ask(this, "Replace all your net logs with this backup?\n\n" + u::basename(path) +
                           "\n\nThe present ones are saved first in the data folder (NetLogs_before_restore_...db).")) return;
        Str safety;
        try { safety = restore_net_logs(db(), path); upgrade(db()); } catch (std::exception& e) { error(this, Str("Restore failed: ") + e.what()); return; }
        const Str n = db().scalar("SELECT COUNT(*) FROM net_session", {}, "0");
        load(0);
        info(this, "Net logs restored (" + n + (n == "1" ? " session" : " sessions") + ").\nThe ones before are saved as " + u::basename(safety));
    }
};
}  // namespace

void open_net_logs(App* app) {
    try {
        if (g_net && g_net->hwnd) {
            if (IsIconic(g_net->hwnd)) ShowWindow(g_net->hwnd, SW_RESTORE);
            SetForegroundWindow(g_net->hwnd);
            return;
        }
        db();
        g_net = new NetLog(app);
    } catch (std::exception& e) { error(app, Str("Net Logs cannot be opened.\n\n") + e.what()); }
}
void flush_net_logs() { if (g_net) try { g_net->flush(); } catch (std::exception&) {} }
void close_net_logs() { if (g_net && g_net->hwnd) DestroyWindow(g_net->hwnd); }
