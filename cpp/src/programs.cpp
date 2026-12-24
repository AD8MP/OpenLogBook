// File > Export WWFF activation logs, File > Export Tiles on the Air activation logs, and Data > Fill in My WWFF from POTA parks.
#include "app.h"
#include "undo.h"
#include "backup.h"
#include <algorithm>
#include <cmath>
using namespace ui;

namespace {
Str count(long long n, const Str& one, const Str& many) { return u::commas(n) + " " + (n == 1 ? one : many); }
Str station(App* app) {
    Str c = u::upper(u::get(app->settings, "station_callsign"));
    return c.empty() ? "NOCALL" : c;
}
Str span(const Activation& a) {
    return fmt_time(u::get(a.qsos.front(), "time_on")) + " - " + fmt_time(u::get(a.qsos.back(), "time_on"));
}
// Asks for a folder and writes the highlighted activations there
void export_files(Window* w, ListView& lv, const std::vector<Activation>& acts, const Str& program, Str (*write)(const Str&, const Activation&),
                  const Str& next) {
    auto sel = lv.selected_ids();
    if (sel.empty()) { info(w, "Highlight the activations to export first."); return; }
    Str folder = pick_folder(w, "Folder for " + program + " files");
    if (folder.empty()) return;
    StrVec lines;
    try {
        for (auto i : sel) {
            auto& a = acts[(size_t)i];
            const Str p = write(folder, a);
            if (lines.size() < 20) lines.push_back(u::basename(p) + "  (" + count((long long)a.qsos.size(), "contact", "contacts") + ")");
        }
    } catch (std::exception& e) { error(w, e.what()); return; }
    if (sel.size() > lines.size()) lines.push_back("and " + std::to_string(sel.size() - lines.size()) + " more");
    info(w, "Wrote to " + folder + ":\n" + u::join(lines, "\n") + "\n\n" + next, program + " export");
}
void buttons(Window* w, Grid* root, int row, ListView& lv, std::function<void()> go, HWND extra = nullptr, int extra_w = 0) {
    Grid* b = root->add_grid(row, 0, EW, 1, 1, {0, S(10), 0, 0});
    b->hgap = S(6);
    if (extra) b->add(extra, 0, 0, extra_w, button_h(), W_);
    b->col_weight(1, 1);
    b->add(w->button("Select all", [&lv]() {
        std::vector<int> all;
        for (int i = 0; i < lv.count(); i++) all.push_back(i);
        lv.select(all, false);
    }), 0, 2, button_w("Select all"), button_h(), E_);
    b->add(w->button("Export selected...", go, true), 0, 3, button_w("Export selected...") + S(16), button_h() + S(4), E_);
}

// ====================================================================== WWFF
class WwffExportDialog : public Window {
public:
    explicit WwffExportDialog(App* app) : app_(app) {
        create("Export WWFF activation logs", 720, 480, app, true, true, 560, 360);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        root.add(label("One file for each area and UTC day, from the contacts with 'My WWFF' filled in. Select the ones to export, then send "
                       "them to the WWFF log manager of the country you were in (wwff.co)."), 0, 0, S(680), line_h() * 2 + S(6), EW, 1, 1, {0, 0, 0, S(6)});
        lv_.attach(this, listview());
        lv_.columns({"Area", "Date (UTC)", "Callsign", "Contacts", "UTC", "In all at this area"}, {100, 100, 100, 74, 110, 170});
        root.add(lv_.hwnd, 1, 0, S(680), S(260), NSEW);
        none_ = label("");
        root.add(none_, 2, 0, S(600), line_h() + S(4), EW);
        HWND h = button("Fill in My WWFF from POTA parks...", [this]() { App* a = app_; close(); post([a]() { open_wwff_match(a); }); });
        buttons(this, &root, 3, lv_, [this]() {
            export_files(this, lv_, acts_, "WWFF", write_wwff, "Send them with a photo of the activation to your WWFF log manager. The addresses are on wwff.co, under National Award Programs.");
        }, h, button_w("Fill in My WWFF from POTA parks..."));
        acts_ = wwff_activations(app->log->conn.query("SELECT * FROM qso WHERE COALESCE(my_wwff_ref,'')<>''"), station(app));
        std::map<Str, long long> total;
        for (auto& a : acts_) total[a.ref + "|" + a.call] += (long long)a.qsos.size();
        std::vector<StrVec> rows;
        for (auto& a : acts_) {
            const long long t = total[a.ref + "|" + a.call];
            rows.push_back({a.ref, fmt_date(a.date), a.call, std::to_string(a.qsos.size()), span(a),
                            t >= 44 ? count(t, "contact", "contacts") : std::to_string(t) + " of the 44 for full credit"});
        }
        lv_.set_rows(rows);
        if (!rows.empty()) lv_.select({(int)rows.size() - 1});
        else { set_text(none_, "No contacts have 'My WWFF' filled in yet. The button below can do it from your POTA parks."); color(none_, RGB(0xb0, 0, 0)); }
        fit_window(this);
        destroy_later();
        show();
    }
private:
    App* app_;
    ListView lv_;
    HWND none_;
    std::vector<Activation> acts_;
};

// ====================================================================== Tiles on the Air
const char* const RANGE = "Contacts in a date and time range (UTC)";
class TilesExportDialog : public Window {
public:
    explicit TilesExportDialog(App* app) : app_(app), ids_(app->selected_ids()) {
        create("Export Tiles on the Air activation logs", 760, 540, app, true, true, 640, 420);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(3, 1);
        root.add(label("A tile is your 6-character grid square, from My Grid. One file for each tile and UTC day, to import at tilesontheair.com "
                       "(Activations > New Activation). Tiles is for portable operating; one contact makes an activation."),
                 0, 0, S(720), line_h() * 2 + S(6), EW, 1, 1, {0, 0, 0, S(6)});
        const Str marked = "Contacts highlighted in the log (" + u::commas((long long)ids_.size()) + ")";
        Grid* g = root.add_grid(1, 0, W_);
        g->hgap = S(8);
        g->add(label("Export"), 0, 0, text_w("Export"), line_h() + S(4), W_);
        which_ = combo({marked, RANGE}, false, ids_.empty() ? Str(RANGE) : marked, [this]() { fill(); });
        g->add(which_, 0, 1, edit_w(42), edit_h(), W_);
        Grid* r = root.add_grid(2, 0, W_, 1, 1, {0, S(8), 0, S(8)});
        r->hgap = S(6);
        int c = 0;
        auto box = [&](const Str& t, const Str& v, int w) {
            r->add(label(t), 0, c++, text_w(t), line_h() + S(4), W_);
            HWND e = edit(v);
            r->add(e, 0, c++, edit_w(w), edit_h(), W_);
            on_command(e, [this](int code) { if (code == EN_CHANGE && ready_) fill(); });
            return e;
        };
        const Str today = u::utc_str("%Y-%m-%d");
        d1_ = box("From", today, 11); t1_ = box("at", "00:00", 6); d2_ = box("to", today, 11); t2_ = box("at", "23:59", 6);
        tile_ = box("     Tile, if not My Grid", "", 9);
        lv_.attach(this, listview());
        lv_.columns({"Tile", "Date (UTC)", "Callsign", "Contacts", "UTC", "Note"}, {80, 100, 100, 74, 110, 230});
        root.add(lv_.hwnd, 3, 0, S(720), S(240), NSEW);
        note_ = label("", nullptr, SS_ENDELLIPSIS);
        root.add(note_, 4, 0, S(700), line_h() + S(4), EW, 1, 1, {0, S(4), 0, 0});
        buttons(this, &root, 5, lv_, [this]() {
            export_files(this, lv_, acts_, "Tiles on the Air", write_tiles, "At tilesontheair.com choose Activations > New Activation > Import ADIF, once for each file.");
        });
        ready_ = true;
        fill();
        fit_window(this);
        destroy_later();
        show();
    }
private:
    App* app_;
    std::vector<long long> ids_;
    HWND which_, d1_, t1_, d2_, t2_, tile_, note_;
    ListView lv_;
    std::vector<Activation> acts_;
    bool ready_ = false;

    // "2026-12-24" + "14:30" -> "202612241430"; "" if it is not a date and time
    Str moment(HWND d, HWND t) {
        Str a, b;
        for (char ch : text(d)) if (isdigit((unsigned char)ch)) a += ch;
        for (char ch : text(t)) if (isdigit((unsigned char)ch)) b += ch;
        if (b.size() == 3) b = "0" + b;
        if (a.size() != 8 || b.size() != 4) return "";
        const int m = atoi(a.substr(4, 2).c_str()), day = atoi(a.substr(6).c_str());
        return m < 1 || m > 12 || day < 1 || day > 31 || b.substr(0, 2) > "23" || b.substr(2) > "59" ? Str() : a + b;
    }
    void fill() {
        const bool range = combo_text(which_) == RANGE;
        for (HWND h : {d1_, t1_, d2_, t2_}) ui::enable(h, range);
        std::vector<Row> qs;
        Str problem;
        const Str tile = u::trim(text(tile_));
        if (!tile.empty() && tile_of(tile).empty()) problem = "The tile is 6 characters, such as EN82nr.";
        if (range) {
            const Str a = moment(d1_, t1_), b = moment(d2_, t2_);
            if (a.empty() || b.empty()) problem = "Type dates as YYYY-MM-DD and times as HH:MM.";
            else if (a > b) problem = "The end is before the start.";
            else if (problem.empty())
                qs = app_->log->conn.query("SELECT * FROM qso WHERE qso_date||SUBSTR(COALESCE(time_on,'')||'0000',1,4) BETWEEN ? AND ?", {a, b});
        } else if (problem.empty()) {
            for (auto id : ids_) if (auto q = app_->log->get_qso(id)) qs.push_back(*q);
        }
        int no_tile = 0;
        acts_ = tiles_activations(qs, station(app_), tile, no_tile);
        const Str home = tile_of(u::get(app_->settings, "my_gridsquare"));
        std::vector<StrVec> rows;
        std::vector<int> all;
        for (auto& a : acts_) {
            bool portable = !tile.empty();
            for (auto& q : a.qsos) for (auto k : {"my_pota_ref", "my_sota_ref", "my_wwff_ref"}) portable = portable || !u::get(q, k).empty();
            rows.push_back({a.ref.substr(0, 4) + u::lower(a.ref.substr(4)), fmt_date(a.date), a.call, std::to_string(a.qsos.size()), span(a),
                            a.ref == home && !portable ? Str("Your home grid: were you portable?") : a.qsos.size() >= 30 ? Str("Tiles requires this file (30 or more)") : Str()});
            all.push_back((int)all.size());
        }
        lv_.set_rows(rows);
        lv_.select(all, false);
        Str t = problem;
        if (t.empty()) {
            t = count((long long)qs.size() - no_tile, "contact", "contacts") + " in " + count((long long)acts_.size(), "activation", "activations") + ".";
            if (no_tile) t += "  " + count(no_tile, "contact has", "contacts have") + " no 6-character My Grid and " + (no_tile == 1 ? "is" : "are") + " left out: type the tile above.";
        }
        set_text(note_, t);
        color(note_, problem.empty() && !no_tile ? RGB(0x33, 0x33, 0x33) : RGB(0xb0, 0, 0));
    }
};

// ====================================================================== My WWFF from the POTA parks
struct Match {
    Str park, park_name; WwffArea area;
    double km = 0, alike = 0;
    bool number = false;             // US-1484 and KFF-1484
    std::vector<long long> ids;      // the contacts to fill in
    int early = 0;                   // contacts from before the area counted
    bool sure() const { return number && alike >= 0.99 && km < 60; }
};
// The words that tell one place from another, without "State Park" and the like
std::set<Str> own_words(const Str& name) {
    static const std::set<Str> kind = {"state", "park", "national", "recreation", "area", "areas", "wildlife", "refuge", "forest", "game", "management", "unit",
        "preserve", "reserve", "natural", "nature", "and", "of", "the", "site", "historic", "historical", "trail", "scenic", "river", "lakeshore", "monument",
        "county", "conservation", "provincial", "regional", "land", "lands", "research", "public", "hunting", "fishing", "access"};
    std::set<Str> all, own;
    Str w;
    for (char ch : u::lower(name) + " ") {
        if (ch == '\'' || ch == '.') continue;
        if (isalnum((unsigned char)ch) || (unsigned char)ch >= 0x80) { w += ch; continue; }
        if (!w.empty()) { all.insert(w); if (!kind.count(w)) own.insert(w); }
        w.clear();
    }
    return own.empty() ? all : own;
}
double alike(const std::set<Str>& a, const std::set<Str>& b) {
    size_t both = 0;
    for (auto& x : a) both += b.count(x);
    return a.empty() || b.empty() ? 0 : double(both) / double(a.size() + b.size() - both);
}
struct Found { std::vector<Match> matches; StrVec none; int filled = 0; };
Found match_parks(const std::vector<Row>& qsos, const std::map<Str, ParkInfo>& parks, const std::vector<WwffArea>& areas) {
    Found f;
    std::map<Str, std::vector<const Row*>> mine;
    for (auto& q : qsos) {
        if (!u::trim(u::get(q, "my_wwff_ref")).empty()) { f.filled++; continue; }
        for (auto& one : refs(u::get(q, "my_pota_ref"))) {
            const Str p = first_pota_park(one);
            if (!p.empty() && (mine[p].empty() || mine[p].back() != &q)) mine[p].push_back(&q);
        }
    }
    std::vector<std::set<Str>> words(areas.size());
    for (auto& [park, list] : mine) {
        auto it = parks.find(park);
        auto at = it == parks.end() ? std::nullopt : grid_to_latlon(it->second.grid);
        if (!at) { f.none.push_back(park); continue; }
        const auto name = own_words(it->second.name);
        Match best;
        for (size_t i = 0; i < areas.size(); i++) {
            auto& a = areas[i];
            const bool number = a.ref.substr(a.ref.find('-') + 1) == park.substr(park.find('-') + 1);
            if ((u::starts(park, "US-") && !u::starts(a.ref, "KFF-")) || (u::starts(park, "CA-") && !u::starts(a.ref, "VEFF-"))) continue;   // across the border
            const double reach = number ? 300 : 60;   // a large forest has its middle far off
            if (std::fabs(a.lat - at->lat) > reach / 111) continue;
            const double km = path_info(at->lat, at->lon, a.lat, a.lon).dist_km;
            if (km > reach) continue;
            if (words[i].empty()) words[i] = own_words(a.name);
            const double s = alike(name, words[i]);
            if (s < 0.5) continue;
            const bool better = s > best.alike + 0.01 || (s > best.alike - 0.01 && (number > best.number || (number == best.number && km < best.km)));
            if (better) { best.area = a; best.km = km; best.alike = s; best.number = number; }
        }
        if (best.alike == 0) { f.none.push_back(park + " " + it->second.name); continue; }
        best.park = park;
        best.park_name = it->second.name;
        for (auto* q : list) {
            const Str d = u::get(*q, "qso_date");
            if ((!best.area.from.empty() && d < best.area.from) || (!best.area.to.empty() && d > best.area.to)) best.early++;
            else best.ids.push_back(u::to_int(u::get(*q, "id")).value_or(0));
        }
        f.matches.push_back(best);
    }
    std::stable_sort(f.matches.begin(), f.matches.end(), [](const Match& a, const Match& b) { return a.sure() < b.sure(); });   // to be checked: first
    return f;
}

class WwffMatchWindow : public Window {
public:
    WwffMatchWindow(App* app, Found f) : app_(app), f_(std::move(f)), on_(f_.matches.size()) {
        create("Fill in My WWFF from POTA parks", 1040, 600, app, true, true, 820, 420);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        root.add(label("The WWFF area with the same name near each of your POTA parks. Tick the ones that are the same place: double-click, or Space "
                       "for the highlighted ones. The rows marked Check are not ticked at first. Nothing is changed until you press Fill in."),
                 0, 0, S(980), line_h() * 2 + S(6), EW, 1, 1, {0, 0, 0, S(6)});
        list_.attach(this, listview());
        list_.columns({"Use", "Your POTA park", "Name", "WWFF area", "Name in the WWFF directory", "Apart", "Contacts", "Note"}, {44, 112, 240, 90, 264, 60, 70, 110});
        list_.on_dblclick = [this]() { toggle(); };
        list_.on_key = [this](int vk) { if (vk == VK_SPACE) toggle(); };
        root.add(list_.hwnd, 1, 0, S(980), S(320), NSEW);
        if (!f_.none.empty())
            root.add(label("No WWFF area found for " + std::to_string(f_.none.size()) + ":  " + u::join(f_.none, ",  "), f_small, SS_NOPREFIX),
                     2, 0, S(980), line_h(f_small) * 3, EW, 1, 1, {0, S(6), 0, 0});
        Grid* b = root.add_grid(3, 0, EW, 1, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        b->add(button("Tick / untick highlighted", [this]() { toggle(); }), 0, 0, button_w("Tick / untick highlighted"), button_h(), W_);
        b->col_weight(1, 1);
        go_ = button("Fill in...", [this]() { apply(); }, true);
        b->add(go_, 0, 1, button_w("Fill in 99,999 contacts..."), button_h(), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 2, button_w("Cancel"), button_h(), E_);
        for (size_t i = 0; i < on_.size(); i++) on_[i] = f_.matches[i].sure() && !f_.matches[i].ids.empty();
        fill();
    }
private:
    App* app_;
    Found f_;
    std::vector<char> on_;
    ListView list_;
    HWND go_;

    std::map<long long, StrVec> chosen() {   // contact -> its areas; one in two parks gets both
        std::map<long long, StrVec> m;
        for (size_t i = 0; i < on_.size(); i++) if (on_[i]) for (auto id : f_.matches[i].ids) m[id].push_back(f_.matches[i].area.ref);
        return m;
    }
    void fill() {
        const Str units = u::get(app_->settings, "units", "mi");
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        for (size_t i = 0; i < f_.matches.size(); i++) {
            auto& m = f_.matches[i];
            StrVec note;
            if (!m.sure()) note.push_back("Check");
            if (m.early) note.push_back(std::to_string(m.early) + " before it counted");
            rows.push_back({on_[i] ? "\xE2\x9C\x93" : "", m.park, m.park_name, m.area.ref, m.area.name, fmt_dist(m.km, units), std::to_string(m.ids.size()), u::join(note, ", ")});
            ids.push_back((long long)i);
        }
        list_.set_rows(std::move(rows), std::move(ids));
        list_.resort();
        const auto n = (long long)chosen().size();
        set_text(go_, n ? "Fill in " + count(n, "contact...", "contacts...") : Str("Fill in..."));
        ui::enable(go_, n > 0);
    }
    void toggle() {
        auto sel = list_.selected_ids();
        if (sel.empty()) return;
        const bool to = !on_[(size_t)sel[0]];
        for (auto i : sel) on_[(size_t)i] = to && !f_.matches[(size_t)i].ids.empty();
        fill();
        list_.select_ids(std::set<long long>(sel.begin(), sel.end()));
    }
    void apply() {
        auto todo = chosen();
        if (todo.empty() || !ask(this, "Fill in My WWFF in " + count((long long)todo.size(), "contact", "contacts") +
                                           "?\n\nNothing else in them changes. A backup of the log is made first, and Edit > Undo takes it back."))
            return;
        HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        Str err, where;
        try {
            Str dir = u::get(app_->settings, "backup_dir");
            if (dir.empty()) dir = u::path_join(u::data_dir(), "backups");
            StrVec b = make_backup(*app_->log, dir, "before-wwff", (int)u::to_int(u::get(app_->settings, "backup_keep", "20")).value_or(20), false,
                                   u::get(app_->settings, "station_callsign"));
            where = b.empty() ? dir : b[0];
            std::vector<long long> ids;
            for (auto& kv : todo) ids.push_back(kv.first);
            undo::save(app_->log->cfg->conn(), *app_->log, "log", "My WWFF from POTA parks (" + std::to_string(ids.size()) + " contacts)", ids, false, {"my_wwff_ref"});
            Tx tx(app_->log->conn);   // all or nothing
            for (auto& [id, areas] : todo) app_->log->update_qso(id, {{"my_wwff_ref", u::join(areas, ",")}});
            tx.commit();
        } catch (std::exception& e) { err = e.what(); }
        SetCursor(old);
        if (!err.empty()) { error(this, "Nothing was changed:\n" + err); return; }
        app_->undo_changed();
        app_->refresh_log();
        info(this, "My WWFF filled in, in " + count((long long)todo.size(), "contact", "contacts") + ".\n\nBackup from before:\n" + where +
                       "\n\nFile > Export WWFF activation logs makes the files to send.");
        close(1);
    }
};
}  // namespace

void open_wwff_export(App* app) { new WwffExportDialog(app); }
void open_tiles_export(App* app) { new TilesExportDialog(app); }

void open_wwff_match(App* app) {
    using Rows = std::vector<Row>;
    auto qsos = std::make_shared<Rows>(app->log->conn.query("SELECT id, qso_date, my_pota_ref, my_wwff_ref FROM qso WHERE COALESCE(my_pota_ref,'')<>''"));
    if (qsos->empty()) { info(app, "No contact in the log has 'My POTA park(s)' filled in."); return; }
    auto* dlg = new ProgressDialog(app, "Fill in My WWFF from POTA parks");
    CallbookDB* cb = app->cb.get();
    using R = std::shared_ptr<Found>;
    run_bg<R>(
        [dlg, cb, qsos]() {
            StatusFn st = [dlg](const Str& m) { post([dlg, m]() { dlg->set_status(m); }); };
            ProgressFn pr = [dlg](int64_t d, int64_t t) { post([dlg, d, t]() { dlg->set_progress(d, t); }); };
            refresh_pota_parks(*cb, st, pr, &dlg->cancel);
            refresh_wwff(*cb, st, pr, &dlg->cancel);
            st("Comparing names and places...");
            return std::make_shared<Found>(match_parks(*qsos, all_pota_parks(*cb), all_wwff(*cb)));
        },
        [app, dlg](R f) {
            const bool stop = dlg->cancel;
            dlg->finish();
            if (stop) return;
            if (f->matches.empty()) {
                info(app, f->none.empty() ? Str("My WWFF is already filled in for every contact from your parks.") : Str("No WWFF area was found for your parks."));
                return;
            }
            WwffMatchWindow w(app, std::move(*f));
            w.run_modal();
        },
        [app, dlg](const Str& e) {
            const bool stop = dlg->cancel;
            dlg->finish();
            if (!stop) error(app, "Could not get the lists of parks:\n" + e);
        });
}
