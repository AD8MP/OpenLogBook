// Edit > Fill blanks: looks up the empty fields of many contacts in the chosen offline and online sources, lists what
// was found for review, and then fills it in. A field that already holds something is never changed.
#include "app.h"
#include "undo.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>

using namespace ui;

namespace {
const COLORREF GREY = RGB(0x66, 0x66, 0x66);

struct Field { Str key, title; bool on; };   // on: ticked the first time the window is opened
const std::vector<Field> FIELDS = {
    {"name", "Name", true}, {"qth", "QTH / City", true}, {"state", "State / Prov", true}, {"cnty", "County", true},
    {"gridsquare", "Grid", true}, {"latlon", "Latitude, longitude", true}, {"distance", "Distance", true}, {"country", "Country", true},
    {"dxcc", "DXCC number", true}, {"cont", "Continent", true}, {"cqz", "CQ zone", true}, {"ituz", "ITU zone", true},
    {"address", "Address", false}, {"email", "Email", false}, {"qsl_via", "QSL via", false}, {"iota", "IOTA", false}};
Str field_title(const Str& k) {
    for (auto& f : FIELDS) if (f.key == k) return f.title;
    return k;
}
const std::set<Str> LOCATION = {"qth", "state", "cnty", "gridsquare"};                 // where the station was
const std::set<Str> ENTITY = {"country", "dxcc", "cont", "cqz", "ituz"};               // what country it was in
// What each source can supply
const std::map<Str, std::set<Str>> SUPPLIES = {
    {"parks", {"gridsquare"}},
    {"callbook", {"name", "qth", "state", "address", "country"}},
    {"log", {"name", "qth", "state", "cnty", "gridsquare", "address", "email", "qsl_via", "iota"}},
    {"cty", {"country", "dxcc", "cont", "cqz", "ituz"}},
    {"qrz", {"name", "qth", "state", "cnty", "gridsquare", "country", "dxcc", "cqz", "ituz", "address", "email", "qsl_via", "iota"}},
    {"hamqth", {"name", "qth", "state", "cnty", "gridsquare", "country", "dxcc", "cont", "cqz", "ituz", "address", "email", "qsl_via", "iota"}}};

bool empty(const Row& q, const Str& k) { return u::trim(u::get(q, k)).empty(); }
bool is_blank(const Row& q, const Str& k) { return k == "latlon" ? empty(q, "lat") || empty(q, "lon") : empty(q, k); }
// Blank, and something that kind of station has: no states or counties for DX
bool wanted(const Row& q, const Str& k) {
    if (!is_blank(q, k)) return false;
    static const std::set<Str> STATES = {"291", "1", "6", "110", "202", "285", "103", "9", "166"}, COUNTIES = {"291", "6", "110"};
    Str d = u::trim(u::get(q, "dxcc"));
    while (d.size() > 1 && d[0] == '0') d.erase(0, 1);
    if (d.empty()) return true;
    if (k == "state") return STATES.count(d) > 0;
    if (k == "cnty") return COUNTIES.count(d) > 0;
    return true;
}
// At a park or summit, or with something after or before the call: not at the home address
bool away(const Row& q) {
    Str c = u::upper(u::trim(u::get(q, "call")));
    return u::contains(c, "/") || !empty(q, "pota_ref") || !empty(q, "sota_ref") || !empty(q, "wwff_ref");
}
std::optional<LatLon> position(const Row& q) {
    if (auto g = grid_to_latlon(u::trim(u::get(q, "gridsquare")))) return g;
    auto la = u::to_double(u::get(q, "lat")), lo = u::to_double(u::get(q, "lon"));
    if (la && lo) return LatLon{*la, *lo};
    return std::nullopt;
}
// The source describes another place than the contact does (the station has moved since): its location is no use.
bool elsewhere(const Row& q, const Row& d) {
    Str a = u::upper(u::trim(u::get(q, "state"))), b = u::upper(u::trim(u::get(d, "state")));
    if (a.size() == 2 && b.size() == 2 && a != b) return true;
    auto dx = u::to_int(u::get(q, "dxcc")), dy = u::to_int(u::get(d, "dxcc"));
    if (dx && dy && *dx != *dy) return true;
    auto p = position(q), r = position(d);
    return p && r && path_info(p->lat, p->lon, r->lat, r->lon).dist_km > 150;
}

struct Found { long long id; Str field, value, source, date, time, call; bool from_new_grid = false, out = false; };
struct Outcome { std::vector<Found> found; size_t calls = 0, calls_done = 0; bool stopped = false; StrVec errors; };

struct Job {   // everything the worker thread needs
    std::vector<Row> rows;                                   // contacts with a blank in a chosen field
    StrVec fields, sources;                                  // sources in the order they are asked
    bool home_for_away = false;                              // also use the home location for portable stations
    Str my_grid;
    std::unordered_map<Str, Row> mine, person;               // your own log: by exact call; name and so on by base call
    std::unordered_map<Str, CountryHit> cty;
    std::map<Str, ParkInfo> parks;
    CallbookDB* cb = nullptr;
    std::shared_ptr<Lookup> lookup;
    std::shared_ptr<QRZLookup> qrz;
    std::shared_ptr<HamQTHLookup> hamqth;
};

Outcome search(Job& job, ProgressDialog* dlg) {
    Outcome out;
    std::map<Str, std::vector<size_t>> by_call;
    for (size_t i = 0; i < job.rows.size(); i++) by_call[u::upper(u::trim(u::get(job.rows[i], "call")))].push_back(i);
    out.calls = by_call.size();
    std::set<Str> fields(job.fields.begin(), job.fields.end());
    if (std::find(job.sources.begin(), job.sources.end(), "parks") != job.sources.end() && fields.count("gridsquare")) {
        try { job.parks = all_pota_parks(*job.cb); } catch (std::exception&) {}   // the list was never downloaded
    }
    std::map<Str, int> fails;        // in a row, per online source
    std::set<Str> off;               // given up on
    double shown = 0;
    for (auto& [call, list] : by_call) {
        if (dlg->cancel) { out.stopped = true; break; }
        if (u::mono_seconds() - shown > 0.2) {
            shown = u::mono_seconds();
            size_t d = out.calls_done, t = out.calls, n = out.found.size();
            post([dlg, d, t, n, c = call]() {
                dlg->set_progress((int64_t)d, (int64_t)t);
                dlg->set_status(u::commas((long long)d) + " of " + u::commas((long long)t) + " callsigns,  " + u::commas((long long)n) + " blanks found,  " + c);
            });
        }
        std::set<std::pair<size_t, Str>> grid_found;
        // May this source fill this field of this contact?
        auto allowed = [&](const Row& q, const Str& k, const Str& src) {
            if (!fields.count(k) || !wanted(q, k) || !SUPPLIES.at(src).count(k)) return false;
            if (src == "parks") return !first_pota_park(u::get(q, "pota_ref")).empty();
            if (LOCATION.count(k) && src != "cty" && !job.home_for_away && away(q)) return false;
            if (ENTITY.count(k) && src != "cty" && u::contains(call, "/")) return false;   // VE3/W1ABC is not in the USA
            return true;
        };
        auto take = [&](Row& q, const Str& k, const Str& v, const Str& src) {
            if (u::trim(v).empty()) return;
            q[k] = u::trim(v);
            out.found.push_back({u::to_int(u::get(q, "id")).value_or(0), k, q[k], src, u::get(q, "qso_date"), u::get(q, "time_on"), call});
        };
        auto use = [&](const Row& d, const Str& src, const Str& name) {
            for (size_t i : list) {
                Row& q = job.rows[i];
                bool moved = elsewhere(q, d);
                for (auto& k : job.fields) {
                    if (!allowed(q, k, src) || (moved && LOCATION.count(k))) continue;
                    take(q, k, u::get(d, k), name);
                }
            }
        };
        // The country list first: it knows the entity from the whole callsign (Hawaii, not United States)
        auto hit = job.cty.find(call);
        if (hit != job.cty.end()) use({{"country", hit->second.country}, {"dxcc", hit->second.dxcc}, {"cont", hit->second.cont}}, "cty", "Country list");
        for (auto& src : job.sources) {
            if (off.count(src)) continue;
            bool needed = false;
            for (size_t i : list) for (auto& k : job.fields) needed |= allowed(job.rows[i], k, src);
            if (!needed) continue;
            if (src == "parks") {
                for (size_t i : list) {
                    Row& q = job.rows[i];
                    if (!allowed(q, "gridsquare", src)) continue;
                    auto p = job.parks.find(first_pota_park(u::get(q, "pota_ref")));
                    if (p != job.parks.end()) take(q, "gridsquare", p->second.grid, "Park " + p->first);
                }
                continue;
            }
            if (src == "cty") {
                if (hit != job.cty.end()) use({{"cqz", hit->second.cqz}, {"ituz", hit->second.ituz}}, "cty", "Country list");
                continue;
            }
            if (src == "log") {
                auto m = job.mine.find(call);
                if (m != job.mine.end()) use(m->second, src, "Your log");
                auto p = job.person.find(base_call(call));
                if (p != job.person.end()) use(p->second, src, "Your log");
                continue;
            }
            if (src == "callbook") {
                std::optional<Row> d;
                try { d = job.lookup->offline(call); } catch (std::exception&) {}
                if (d) use(*d, src, u::get(*d, "source", "Callbook"));
                continue;
            }
            // Online. Portable calls are seldom listed as such: then ask for the home call
            Str title = lookup_method_title(src);
            try {
                auto ask_for = [&](const Str& c) { return src == "qrz" ? job.qrz->lookup(c) : job.hamqth->lookup(c); };
                std::optional<Row> d = ask_for(call);
                if (!d && base_call(call) != call && !dlg->cancel) d = ask_for(base_call(call));
                fails[src] = 0;
                if (!d) continue;
                Str g = u::get(*d, "geoloc");   // QRZ only guessed the place from the state or country
                if (g == "state" || g == "dxcc" || g == "none") { d->erase("gridsquare"); d->erase("lat"); d->erase("lon"); }
                use(*d, src, u::get(*d, "source", title));
            } catch (std::exception& e) {
                if (++fails[src] >= 3) {   // wrong password, no internet, or the day's limit: don't ask thousands of times
                    off.insert(src);
                    out.errors.push_back(title + " stopped answering and was left out from " + call + " on: " + e.what());
                }
            }
        }
        out.calls_done++;
    }
    // Worked out from the grid, once the grids are known
    std::unordered_set<long long> new_grid;
    for (auto& f : out.found) if (f.field == "gridsquare") new_grid.insert(f.id);
    auto home = grid_to_latlon(job.my_grid);
    for (auto& q : job.rows) {
        auto at = grid_to_latlon(u::trim(u::get(q, "gridsquare")));
        long long id = u::to_int(u::get(q, "id")).value_or(0);
        auto add = [&](const Str& k, const Str& v) {
            out.found.push_back({id, k, v, "From the grid", u::get(q, "qso_date"), u::get(q, "time_on"), u::upper(u::trim(u::get(q, "call"))), new_grid.count(id) > 0});
        };
        if (at && fields.count("latlon") && is_blank(q, "latlon")) add("latlon", u::fmt("%.5f, %.5f", at->lat, at->lon));
        if (fields.count("distance") && is_blank(q, "distance")) {
            auto their = position(q), my = grid_to_latlon(u::trim(u::get(q, "my_gridsquare")));
            if (!my && empty(q, "my_gridsquare")) my = home;
            if (their && my) add("distance", u::fmt("%.0f", path_info(my->lat, my->lon, their->lat, their->lon).dist_km));
        }
    }
    return out;
}

// ====================================================================== review
class FillReview : public Window {
public:
    FillReview(App* app, Outcome o) : app_(app), o_(std::move(o)) {
        create("Fill blanks - review", 980, 600, app, true, true, 760, 400);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(2, 1);
        Grid* top = root.add_grid(0, 0, EW);
        top->hgap = S(8);
        top->col_weight(0, 1);
        top->add(label("These were blank and can be filled in. Nothing is changed until you press Fill.", nullptr, SS_ENDELLIPSIS | SS_CENTERIMAGE), 0, 0, S(480), edit_h(), EW);
        StrVec names = {"All fields"};
        for (auto& f : FIELDS)
            if (std::any_of(o_.found.begin(), o_.found.end(), [&](auto& x) { return x.field == f.key; })) names.push_back(f.title);
        top->add(label("Show", nullptr, SS_CENTERIMAGE), 0, 1, text_w("Show") + S(2), edit_h(), E_);
        show_ = combo(names, false, names[0], [this]() { fill(); });
        top->add(show_, 0, 2, edit_w(20) + S(18), edit_h(), E_);
        sum_ = label("", f_bold, SS_NOPREFIX);
        root.add(sum_, 1, 0, S(900), line_h(f_bold) * 2 + S(2), EW, 1, 1, {0, S(8), 0, S(4)});
        list_.attach(this, listview());
        list_.then_by[0] = 1;
        list_.columns({"Date", "UTC", "Call", "Field", "Will be filled with", "Found in"}, {88, 50, 110, 150, 340, 150});
        list_.on_key = [this](int vk) { if (vk == VK_DELETE) leave_out(); };
        root.add(list_.hwnd, 2, 0, S(740), S(280), NSEW);
        StrVec notes = o_.errors;
        if (o_.stopped) notes.insert(notes.begin(), "Stopped after " + u::commas((long long)o_.calls_done) + " of " + u::commas((long long)o_.calls) +
                                                        " callsigns. You can fill these in now and run it again for the rest.");
        int r = 3;
        for (auto& n : notes) {
            HWND h = label(n, f_small, SS_ENDELLIPSIS | SS_NOPREFIX);
            color(h, RGB(0xb0, 0x30, 0x00));
            root.add(h, r++, 0, S(700), line_h(f_small), EW, 1, 1, {0, S(6), 0, 0});
        }
        Grid* b = root.add_grid(r, 0, EW, 1, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        b->add(button("Leave out highlighted", [this]() { leave_out(); }), 0, 0, button_w("Leave out highlighted"), button_h(), W_);
        b->add(button("Put all back", [this]() { if (writing_) return; for (auto& x : o_.found) x.out = false; fill(); }), 0, 1, button_w("Put all back"), button_h(), W_);
        b->col_weight(2, 1);
        go_ = button("Fill", [this]() { apply(); });
        b->add(go_, 0, 2, button_w("Fill 99,999 blanks..."), button_h(), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 3, button_w("Cancel"), button_h(), E_);
        fill();
        destroy_later();
        show();
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { close(); return true; }
        return false;
    }
private:
    App* app_;
    Outcome o_;
    HWND show_, sum_, go_;
    bool writing_ = false;   // the list must not change, nor a second fill start, until it is done
    ListView list_;

    static Str plural(size_t n, const Str& one) { return u::commas((long long)n) + " " + one + (n == 1 ? "" : "s"); }
    void fill() {
        Str only = combo_text(show_), units = u::get(app_->settings, "units", "mi");
        std::vector<StrVec> rows;
        std::vector<long long> idx;
        std::map<Str, size_t> per;
        std::set<long long> ids;
        size_t total = 0;
        for (size_t i = 0; i < o_.found.size(); i++) {
            auto& f = o_.found[i];
            if (f.out) continue;
            total++;
            per[f.field]++;
            ids.insert(f.id);
            if (only != "All fields" && only != field_title(f.field)) continue;
            Str v = f.field == "distance" ? fmt_dist(u::to_double(f.value).value_or(0), units) : f.value;
            rows.push_back({fmt_date(f.date), fmt_time(f.time), f.call, field_title(f.field), v, f.source});
            idx.push_back((long long)i);
        }
        list_.set_rows(std::move(rows), std::move(idx));
        list_.select({});
        list_.resort();
        StrVec parts;
        for (auto& f : FIELDS) if (per.count(f.key)) parts.push_back(f.title + " " + u::commas((long long)per[f.key]));
        set_text(sum_, total ? plural(total, "blank") + " in " + plural(ids.size(), "contact") + ":  " + u::join(parts, ",  ") : Str("Nothing left to fill in."));
        set_text(go_, total ? "Fill " + plural(total, "blank") + "..." : Str("Fill"));
        ui::enable(go_, total > 0 && !writing_);
    }
    void leave_out() {
        if (writing_) return;
        auto sel = list_.selected_ids();
        if (sel.empty()) { info(this, "Highlight the lines to leave out first."); return; }
        std::unordered_set<long long> grids;
        for (auto i : sel) {
            auto& f = o_.found[(size_t)i];
            f.out = true;
            if (f.field == "gridsquare") grids.insert(f.id);
        }
        for (auto& f : o_.found) if (f.from_new_grid && grids.count(f.id)) f.out = true;   // no grid, nothing worked out from it
        fill();
    }
    void apply() {
        if (writing_) return;
        writing_ = true;
        if (!write()) { writing_ = false; ui::enable(go_, true); }
    }
    bool write() {   // false: nothing was started
        std::map<long long, Row> by_id;
        size_t total = 0;
        for (auto& f : o_.found) {
            if (f.out) continue;
            total++;
            if (f.field == "latlon") {
                auto p = u::split(f.value, ',', true);
                if (p.size() == 2) { by_id[f.id]["lat"] = u::trim(p[0]); by_id[f.id]["lon"] = u::trim(p[1]); }
            } else by_id[f.id][f.field] = f.value;
        }
        if (by_id.empty()) return false;
        if (!ask(this, "Fill in " + plural(total, "blank") + " in " + plural(by_id.size(), "contact") + "?\n\nFields that already hold something are not "
                           "changed. You can undo this with Edit > Undo."))
            return false;
        std::vector<long long> ids;
        StrVec cols;   // every field this may fill in
        for (auto& kv : by_id) {
            ids.push_back(kv.first);
            for (auto& f : kv.second) if (std::find(cols.begin(), cols.end(), f.first) == cols.end()) cols.push_back(f.first);
        }
        App* app = app_;
        HWND me = hwnd;
        ui::enable(go_, false);
        try {
            undo::save(app->log->cfg->conn(), *app->log, "log", "fill blanks (" + plural(ids.size(), "contact") + ")", ids, false, cols);
        } catch (std::exception& e) {
            warn(this, Str("The contacts could not be kept for Undo, so nothing was changed.\n\n") + e.what());
            return false;
        }
        auto* dlg = new ProgressDialog(this, "Filling in", false);
        run_bg<std::pair<long long, long long>>(
            [app, by_id, dlg]() {
                auto conn = app->log->new_connection();
                long long blanks = 0, contacts = 0;
                size_t i = 0;
                Tx tx(*conn);
                for (auto& [id, vals] : by_id) {
                    if (i++ % 200 == 0) { size_t d = i, t = by_id.size(); post([dlg, d, t]() { dlg->set_progress((int64_t)d, (int64_t)t); }); }
                    auto q = conn->one("SELECT * FROM qso WHERE id=?", {id});
                    if (!q) continue;
                    Row upd;
                    for (auto& [k, v] : vals) if (empty(*q, k)) { upd[k] = v; if (k != "lon") blanks++; }   // still blank now?
                    if (upd.empty()) continue;
                    if (u::get(*q, "qrzcom_qso_upload_status") == "Y") upd["qrzcom_qso_upload_status"] = "M";   // changed since upload
                    app->log->update_qso(id, upd, conn.get());
                    contacts++;
                }
                tx.commit();
                return std::make_pair(blanks, contacts);
            },
            [app, me, dlg](std::pair<long long, long long> n) {
                dlg->finish();
                app->undo_changed();
                app->refresh_log();
                app->status("Fill blanks: " + plural((size_t)n.first, "blank") + " filled in " + plural((size_t)n.second, "contact") + ".");
                if (Window* w = Window::from(me)) w->close();
            },
            [this, me, dlg](const Str& e) {
                dlg->finish();
                if (!IsWindow(me)) return;
                writing_ = false;
                ui::enable(go_, true);
                error(this, "Nothing was changed: " + e);
            });
        return true;
    }
};

// ====================================================================== choices
class FillBlanks : public Window {
public:
    explicit FillBlanks(App* app) : app_(app), sel_(app->selected_ids()) {
        create("Fill blanks in the log", 760, 480, app, false, true);
        root.margin = S(12);
        root.vgap = S(6);
        root.hgap = S(8);
        root.col_weight(0, 1);
        rows_ = app->log->conn.query("SELECT id, qso_date, time_on, call, name, qth, state, cnty, gridsquare, lat, lon, distance, country, dxcc, cont, "
                                     "cqz, ituz, address, email, qsl_via, iota, pota_ref, sota_ref, wwff_ref, my_gridsquare FROM qso "
                                     "ORDER BY qso_date DESC, time_on DESC");
        int r = 0;
        Grid* who = root.add_grid(r++, 0, W_);
        who->hgap = S(8);
        who->vgap = S(6);
        auto lab = [&](int row, const Str& t) { who->add(label(t, nullptr, SS_CENTERIMAGE), row, 0, text_w("Dates from") + S(4), edit_h(), W_); };
        lab(0, "Contacts");
        StrVec which;
        if (!sel_.empty()) which.push_back("Highlighted in the log (" + u::commas((long long)sel_.size()) + ")");
        which.push_back("Shown in the log list (" + u::commas((long long)app->shown_ids.size()) + ")");
        which.push_back("Entire log (" + u::commas((long long)rows_.size()) + ")");
        which_ = combo(which, false, sel_.size() > 1 ? which[0] : which.back(), [this]() { count(); });
        who->add(which_, 0, 1, edit_w(40) + S(18), edit_h(), W_);
        lab(1, "Dates from");
        Grid* dt = who->add_grid(1, 1, W_);
        dt->hgap = S(8);
        from_ = edit();
        dt->add(from_, 0, 0, edit_w(11), edit_h(), W_);
        dt->add(label("to", nullptr, SS_CENTERIMAGE), 0, 1, text_w("to") + S(2), edit_h(), W_);
        to_ = edit();
        dt->add(to_, 0, 2, edit_w(11), edit_h(), W_);
        const Str dates = date_hint() + ", UTC; leave empty for no limit";
        HWND dh = label(dates, f_small, SS_CENTERIMAGE);
        color(dh, GREY);
        dt->add(dh, 0, 3, text_w(dates, f_small) + S(4), edit_h(), W_);
        for (HWND h : {from_, to_}) on_command(h, [this](int code) { if (code == EN_CHANGE) count(); });

        Grid* fh = root.add_grid(r++, 0, EW, 1, 1, {0, S(8), 0, 0});
        fh->hgap = S(6);
        fh->col_weight(0, 1);
        const Str head = "Fields to check (how many are blank)";
        fh->add(label(head, f_bold, SS_CENTERIMAGE), 0, 0, text_w(head, f_bold) + S(4), button_h(), W_);
        fh->add(button("All", [this]() { tick_all(true); }), 0, 1, button_w("None"), button_h(), E_);
        fh->add(button("None", [this]() { tick_all(false); }), 0, 2, button_w("None"), button_h(), E_);
        Grid* fg = root.add_grid(r++, 0, W_);
        fg->hgap = S(10);
        fg->vgap = S(2);
        std::set<Str> on = chosen("fill_fields");
        bool first = !app->settings.count("fill_fields");
        int cw = text_w("Latitude, longitude (99,999)") + S(26);
        for (size_t i = 0; i < FIELDS.size(); i++) {
            HWND h = check(FIELDS[i].title, first ? FIELDS[i].on : on.count(FIELDS[i].key) > 0, [this]() { ready(); });
            fields_.push_back(h);
            fg->add(h, (int)i % 4, (int)i / 4, cw, edit_h(), W_);
        }
        const Str sh = "Look in";
        root.add(label(sh, f_bold), r++, 0, text_w(sh, f_bold) + S(4), line_h(f_bold), W_, 1, 1, {0, S(8), 0, 0});
        Grid* sg = root.add_grid(r++, 0, W_);
        sg->hgap = S(16);
        sg->vgap = S(2);
        std::set<Str> son = chosen("fill_sources");
        bool sfirst = !app->settings.count("fill_sources");
        auto meta = app->cb->get_meta();
        auto src = [&](int row, int col, const Str& key, Str t, bool usable, const Str& why) {
            if (!usable) t += " - " + why;
            HWND h = check(t, usable && (sfirst || son.count(key)), [this]() { ready(); });
            ui::enable(h, usable);
            sources_.push_back({key, h});
            sg->add(h, row, col, text_w(t) + S(26), edit_h(), W_);
        };
        src(0, 0, "callbook", "Offline: USA and Canada callsign lists", !u::get(meta, "fcc_count").empty() || !u::get(meta, "ised_count").empty(), "not downloaded");
        src(1, 0, "cty", "Offline: country list", app->resolver->loaded(), "not downloaded");
        src(2, 0, "parks", "Offline: POTA park list (grid of their park)", !u::get(meta, "pota_parks_epoch").empty(), "not downloaded");
        src(0, 1, "log", "Offline: your other contacts with the station", true, "");
        src(1, 1, "qrz", "Online: QRZ.com", (bool)app->qrz, "needs your account (Settings)");
        src(2, 1, "hamqth", "Online: HamQTH.com", (bool)app->hamqth, "needs your account (Settings)");
        const Str ht = "Use the home town, state, county and grid for portable stations and parks too (often wrong)";
        home_ = check(ht, false);
        root.add(home_, r++, 0, text_w(ht) + S(26), edit_h(), W_, 1, 1, {0, S(6), 0, 0});
        note_ = label("", f_small, SS_NOPREFIX);
        color(note_, GREY);
        root.add(note_, r++, 0, S(720), line_h(f_small) * 3 + S(4), EW, 1, 1, {0, S(4), 0, 0});
        Grid* b = root.add_grid(r++, 0, E_);
        b->hgap = S(8);
        go_ = button("Look them up", [this]() { start(); });
        b->add(go_, 0, 0, button_w("Look them up"), button_h(), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        count();
        destroy_later();
        show();
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && !busy_) { close(); return true; }
        return false;
    }
private:
    App* app_;
    std::vector<long long> sel_;
    std::vector<Row> rows_;            // the whole log, newest first
    std::vector<size_t> picked_;       // the chosen contacts, as places in rows_
    HWND which_, from_, to_, home_, note_, go_;
    std::vector<HWND> fields_;
    std::vector<std::pair<Str, HWND>> sources_;
    bool busy_ = false, dates_ok_ = true;

    std::set<Str> chosen(const Str& setting) {
        std::set<Str> s;
        for (auto& k : u::split(u::get(app_->settings, setting), ',', true)) s.insert(k);
        return s;
    }
    void tick_all(bool on) { for (HWND h : fields_) set_check(h, on); ready(); }
    void count() {
        Str w = combo_text(which_);
        bool all = u::starts(w, "Entire");
        std::unordered_set<long long> ids;
        if (!all) for (auto id : u::starts(w, "Highlighted") ? sel_ : app_->shown_ids) ids.insert(id);
        auto date = [](HWND h) { Str t = u::trim(text(h)); return t.empty() ? Str() : parse_date(t).empty() ? Str("bad") : parse_date(t); };
        Str a = date(from_), b = date(to_);
        dates_ok_ = a != "bad" && b != "bad";
        picked_.clear();
        std::vector<long long> n(FIELDS.size());
        if (dates_ok_)
            for (size_t i = 0; i < rows_.size(); i++) {
                auto& q = rows_[i];
                Str d = u::get(q, "qso_date");
                if ((!a.empty() && d < a) || (!b.empty() && d > b)) continue;
                if (!all && !ids.count(u::to_int(u::get(q, "id")).value_or(0))) continue;
                picked_.push_back(i);
                for (size_t f = 0; f < FIELDS.size(); f++) n[f] += wanted(q, FIELDS[f].key);
            }
        for (size_t f = 0; f < FIELDS.size(); f++) set_text(fields_[f], FIELDS[f].title + " (" + u::commas(n[f]) + ")");
        ready();
    }
    StrVec ticked_fields() {
        StrVec v;
        for (size_t i = 0; i < FIELDS.size(); i++) if (checked(fields_[i])) v.push_back(FIELDS[i].key);
        return v;
    }
    bool source_on(const Str& k) {
        for (auto& [key, h] : sources_) if (key == k) return checked(h);
        return false;
    }
    void ready() {
        if (busy_) return;
        auto f = ticked_fields();
        std::set<Str> calls;
        size_t contacts = 0;
        for (size_t i : picked_) {
            bool any = false;
            for (auto& k : f) any |= wanted(rows_[i], k);
            if (any) { contacts++; calls.insert(u::upper(u::trim(u::get(rows_[i], "call")))); }
        }
        Str msg;
        if (!dates_ok_) msg = "Type the dates as " + date_hint() + " (or YYYYMMDD), or leave them empty.";
        else if (picked_.empty()) msg = "No contacts are chosen.";
        else if (f.empty()) msg = "Tick at least one field.";
        else if (!contacts) msg = "None of these fields is blank in the chosen contacts.";
        else {
            msg = u::commas((long long)contacts) + " contacts with " + u::commas((long long)calls.size()) + " callsigns to look up. You see everything that is found before "
                  "the log is changed. The sources are asked in your Lookup methods order, each for what is still blank.";
            if (source_on("qrz") || source_on("hamqth"))
                msg += " Online lookups go one callsign at a time, so thousands of them take a while; Cancel keeps what was found.";
        }
        set_text(note_, msg);
        ui::enable(go_, dates_ok_ && contacts > 0 && !f.empty());
    }
    void start() {
        auto job = std::make_shared<Job>();
        job->fields = ticked_fields();
        StrVec on;
        for (auto& [k, h] : sources_) if (checked(h)) on.push_back(k);
        Settings keep = {{"fill_fields", u::join(job->fields, ",")}, {"fill_sources", u::join(on, ",")}};
        for (auto& [k, v] : keep) app_->settings[k] = v;
        app_->log->set_settings(keep);
        if (source_on("parks")) job->sources.push_back("parks");
        for (auto& m : lookup_methods(app_->settings)) if (source_on(m.key)) job->sources.push_back(m.key);
        job->home_for_away = checked(home_);
        job->my_grid = u::get(app_->settings, "my_gridsquare");
        job->cb = app_->cb.get();
        job->lookup = app_->lookup;
        job->qrz = app_->qrz;
        job->hamqth = app_->hamqth;
        for (size_t i : picked_) {
            auto& q = rows_[i];
            bool any = false;
            for (auto& k : job->fields) any |= wanted(q, k);
            if (any) job->rows.push_back(q);
        }
        if (source_on("log"))
            for (auto& q : rows_) {   // newest first: the first value met is kept
                Str call = u::upper(u::trim(u::get(q, "call")));
                Row &m = job->mine[call], &p = job->person[base_call(call)];
                bool home = !away(q);
                if (home && m.count("state") + m.count("gridsquare") && elsewhere(q, m)) home = false;   // from before they moved
                for (auto& k : SUPPLIES.at("log")) {
                    if (empty(q, k) || (LOCATION.count(k) && !home)) continue;
                    if (empty(m, k)) m[k] = u::get(q, k);
                    if ((k == "name" || k == "email") && empty(p, k)) p[k] = u::get(q, k);
                }
            }
        if (source_on("cty"))
            for (auto& q : job->rows) {
                Str call = u::upper(u::trim(u::get(q, "call")));
                if (job->cty.count(call)) continue;
                if (auto h = app_->resolver->resolve(call)) job->cty[call] = *h;
            }
        busy_ = true;
        ui::enable(go_, false);
        auto* dlg = new ProgressDialog(this, "Filling blanks: looking up");
        HWND me = hwnd;
        App* app = app_;
        run_bg<std::shared_ptr<Outcome>>(
            [job, dlg]() { return std::make_shared<Outcome>(search(*job, dlg)); },
            [this, me, app, dlg](std::shared_ptr<Outcome> o) {
                dlg->finish();
                if (!IsWindow(me)) return;
                busy_ = false;
                ready();
                if (o->found.empty()) {
                    info(this, (o->stopped ? Str("Stopped. ") : Str()) + "Nothing was found for these blanks." +
                                   (o->errors.empty() ? "" : "\n\n" + u::join(o->errors, "\n")));
                    return;
                }
                close();
                new FillReview(app, std::move(*o));
            },
            [this, me, dlg](const Str& e) {
                dlg->finish();
                if (!IsWindow(me)) return;
                busy_ = false;
                ready();
                error(this, "The lookup stopped: " + e + "\n\nNothing was changed.");
            });
    }
};
}  // namespace

void open_fill_blanks(App* app) {
    if (app->log->count() == 0) { info(app, "The log is empty."); return; }
    new FillBlanks(app);
}
