// Tools > Update grids from POTA parks: compare every contact's grids with its parks, review, then update.
#include "app.h"
#include "undo.h"
#include "backup.h"
#include <algorithm>
using namespace ui;

namespace {
struct Change {
    long long id = 0;
    bool mine = false;            // my grid (My POTA) or the contact's grid (Their POTA)
    Str date, time, call, listed, ref, park, old_grid, new_grid;
    int regions = 1;              // states / provinces the park lies in
    double moved_km = -1;
    bool out = false;             // left out by the user
};
struct Scan {
    std::vector<Change> changes;
    long long with_park = 0, same = 0, no_number = 0, unknown = 0;   // counted per grid
    Str error;
};

Scan scan_log(LogDB& log, const std::map<Str, ParkInfo>& parks) {
    Scan s;
    for (auto& q : log.conn.query("SELECT id, call, qso_date, time_on, pota_ref, my_pota_ref, gridsquare, my_gridsquare FROM qso "
                                  "WHERE COALESCE(pota_ref,'')<>'' OR COALESCE(my_pota_ref,'')<>'' "
                                  "ORDER BY qso_date DESC, time_on DESC, id DESC")) {
        for (bool mine : {false, true}) {
            Str field = u::trim(u::get(q, mine ? "my_pota_ref" : "pota_ref"));
            if (field.empty()) continue;
            s.with_park++;
            Str ref = first_pota_park(field);
            if (ref.empty()) { s.no_number++; continue; }
            auto it = parks.find(ref);
            if (it == parks.end()) { s.unknown++; continue; }
            Str old = u::trim(u::get(q, mine ? "my_gridsquare" : "gridsquare")), grid = it->second.grid;
            // the same square, or the same square given more exactly, needs nothing
            if (u::starts(u::upper(old), u::upper(grid))) { s.same++; continue; }
            Change c;
            c.id = u::to_int(u::get(q, "id")).value_or(0);
            c.mine = mine;
            c.date = u::get(q, "qso_date");
            c.time = u::get(q, "time_on");
            c.call = u::get(q, "call");
            c.listed = field;
            c.ref = ref;
            c.park = it->second.name;
            c.regions = it->second.regions;
            c.old_grid = old;
            c.new_grid = grid;
            auto a = grid_to_latlon(old), b = grid_to_latlon(grid);
            if (a && b) c.moved_km = path_info(a->lat, a->lon, b->lat, b->lon).dist_km;
            s.changes.push_back(c);
        }
    }
    return s;
}

class GridWindow : public Window {
public:
    GridWindow(App* app, Scan s) : app_(app), scan_(std::move(s)) {
        create("Update grids from POTA parks", 1080, 640, app, true, true, 860, 420);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(3, 1);
        Str intro = "These grids differ from the park listed in the contact (the first park, if there are several). "
                    "Nothing is changed until you press Update.";
        root.add(label(intro, nullptr, SS_ENDELLIPSIS), 0, 0, S(700), line_h(), EW);
        Grid* opt = root.add_grid(1, 0, W_, 1, 1, {0, S(8), 0, 0});
        opt->hgap = S(14);
        int c = 0;
        auto tick = [&](const Str& t, bool on) {
            HWND h = check(t, on, [this]() { fill(); });
            opt->add(h, 0, c++, text_w(t) + S(26), edit_h(), W_);
            return h;
        };
        theirs_ = tick("Contacts' grids (Their POTA)", true);
        mine_ = tick("My grids (My POTA)", true);
        empty_ = tick("Only fill in missing grids", false);
        wide_ = tick("Skip parks in several states/provinces", false);
        sum_ = label("", f_bold, SS_ENDELLIPSIS | SS_NOPREFIX);
        root.add(sum_, 2, 0, S(700), line_h(f_bold) + S(2), EW, 1, 1, {0, S(8), 0, S(4)});
        list_.attach(this, listview());
        list_.then_by[0] = 1;   // by date and time
        list_.columns({"Date", "UTC", "Call", "Grid of", "Park", "Park name", "Old grid", "New grid", "Moves", "Note"},
                      {84, 48, 92, 66, 78, 260, 76, 76, 74, 150});
        list_.on_key = [this](int vk) { if (vk == VK_DELETE) leave_out(); };
        root.add(list_.hwnd, 3, 0, S(760), S(300), NSEW);
        Str skipped;
        auto add = [&](long long n, const Str& t) { if (n) skipped += (skipped.empty() ? "" : ",  ") + u::commas(n) + " " + t; };
        add(scan_.same, "already match");
        add(scan_.no_number, "have no park number in the park box");
        add(scan_.unknown, "name a park POTA does not list");
        if (!skipped.empty())
            root.add(label("Not listed:  " + skipped, f_small, SS_ENDELLIPSIS), 4, 0, S(700), line_h(f_small), EW, 1, 1, {0, S(6), 0, 0});
        Grid* b = root.add_grid(5, 0, EW, 1, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        HWND lo = button("Leave out highlighted", [this]() { leave_out(); });
        b->add(lo, 0, 0, button_w("Leave out highlighted"), button_h(), W_);
        HWND pb = button("Put all back", [this]() { for (auto& x : scan_.changes) x.out = false; fill(); });
        b->add(pb, 0, 1, button_w("Put all back"), button_h(), W_);
        b->col_weight(2, 1);
        go_ = button("Update grids...", [this]() { apply(); });
        b->add(go_, 0, 2, button_w("Update 99,999 grids..."), button_h(), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 3, button_w("Cancel"), button_h(), E_);
        fill();
    }

private:
    App* app_;
    Scan scan_;
    HWND theirs_, mine_, empty_, wide_, sum_, go_;
    ListView list_;
    std::vector<size_t> shown_;

    static Str count(size_t n, const Str& one, const Str& many) { return u::commas((long long)n) + " " + (n == 1 ? one : many); }
    void tally(size_t& theirs, size_t& mine, size_t& contacts) {
        std::set<long long> ids;
        theirs = mine = 0;
        for (size_t i : shown_) {
            (scan_.changes[i].mine ? mine : theirs)++;
            ids.insert(scan_.changes[i].id);
        }
        contacts = ids.size();
    }
    void fill() {
        bool t = checked(theirs_), m = checked(mine_), e = checked(empty_), w = checked(wide_);
        Str units = u::get(app_->settings, "units", "mi");
        shown_.clear();
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        for (size_t i = 0; i < scan_.changes.size(); i++) {
            auto& c = scan_.changes[i];
            if (c.out || !(c.mine ? m : t) || (e && !c.old_grid.empty()) || (w && c.regions > 1)) continue;
            shown_.push_back(i);
            StrVec note;
            if (c.regions > 1) note.push_back("in " + std::to_string(c.regions) + " states/prov.");
            if (u::contains(c.listed, ",")) note.push_back("first of several");
            if (!u::contains(u::upper(c.listed), c.ref)) note.push_back("was " + c.listed.substr(0, 12));
            rows.push_back({fmt_date(c.date), fmt_time(c.time), c.call, c.mine ? "Mine" : "Contact", c.ref, c.park, c.old_grid,
                            c.new_grid, c.moved_km < 0 ? "" : fmt_dist(c.moved_km, units), u::join(note, ", ")});
            ids.push_back((long long)i);
        }
        list_.set_rows(std::move(rows), std::move(ids));
        list_.select({});
        list_.resort();
        size_t a, b, n;
        tally(a, b, n);
        set_text(sum_, shown_.empty() ? Str("Nothing to update with these choices.")
                                      : count(a, "contact grid", "contact grids") + " and " + count(b, "of my grids", "of my grids") +
                                            " to update, in " + count(n, "contact", "contacts"));
        set_text(go_, shown_.empty() ? Str("Update grids...") : "Update " + count(shown_.size(), "grid...", "grids..."));
        ui::enable(go_, !shown_.empty());
    }
    void leave_out() {
        auto sel = list_.selected_ids();
        if (sel.empty()) { info(this, "Highlight the contacts to leave out first."); return; }
        for (auto i : sel) scan_.changes[(size_t)i].out = true;
        fill();
    }
    void apply() {
        size_t a, b, n;
        tally(a, b, n);
        if (!n) return;
        if (!ask(this, "Update " + count(a, "contact grid", "contact grids") + " and " + count(b, "of my grids", "of my grids") + " in " +
                           count(n, "contact", "contacts") + "?\n\nDistances are worked out again. The old grids are replaced; "
                           "a backup of the log is made first."))
            return;
        HCURSOR old = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        Str err, where;
        long long done = 0;
        try {
            Str dir = u::get(app_->settings, "backup_dir");
            if (dir.empty()) dir = u::path_join(u::data_dir(), "backups");
            StrVec f = make_backup(*app_->log, dir, "before-grids", (int)u::to_int(u::get(app_->settings, "backup_keep", "20")).value_or(20),
                                   false, u::get(app_->settings, "station_callsign"));
            where = f.empty() ? dir : f[0];
            done = write();
        } catch (std::exception& e) {
            err = e.what();
        }
        SetCursor(old);
        if (!err.empty()) { error(this, "Nothing was changed:\n" + err); return; }
        app_->undo_changed();
        app_->refresh_log();
        info(this, count((size_t)done, "contact", "contacts") + " updated.\n\nBackup from before the update:\n" + where);
        close(1);
    }
    long long write() {
        std::map<long long, std::vector<const Change*>> by_id;
        for (size_t i : shown_) by_id[scan_.changes[i].id].push_back(&scan_.changes[i]);
        Str home = u::get(app_->settings, "my_gridsquare");
        long long done = 0;
        std::vector<long long> ids;
        for (auto& kv : by_id) ids.push_back(kv.first);
        undo::save(app_->log->cfg->conn(), *app_->log, "log", "grid update (" + std::to_string(ids.size()) + " contacts)", ids, false,
                   {"gridsquare", "my_gridsquare", "lat", "lon", "distance"});
        Tx tx(app_->log->conn);   // all or nothing
        for (auto& [id, list] : by_id) {
            auto q = app_->log->get_qso(id);
            if (!q) continue;
            Row d;
            for (auto* c : list) {
                d[c->mine ? "my_gridsquare" : "gridsquare"] = c->new_grid;
                if (c->mine) continue;
                if (auto ll = grid_to_latlon(c->new_grid)) {
                    d["lat"] = u::fmt("%.5f", ll->lat);
                    d["lon"] = u::fmt("%.5f", ll->lon);
                }
            }
            auto now = [&](const Str& k) { return d.count(k) ? d[k] : u::get(*q, k); };
            auto my = grid_to_latlon(now("my_gridsquare").empty() ? home : now("my_gridsquare"));
            auto their = grid_to_latlon(now("gridsquare"));
            if (!their) {
                auto la = u::to_double(now("lat")), lo = u::to_double(now("lon"));
                if (la && lo) their = LatLon{*la, *lo};
            }
            if (my && their) d["distance"] = u::fmt("%.0f", path_info(my->lat, my->lon, their->lat, their->lon).dist_km);
            if (u::get(*q, "qrzcom_qso_upload_status") == "Y") d["qrzcom_qso_upload_status"] = "M";   // changed since the upload
            app_->log->update_qso(id, d);
            done++;
        }
        tx.commit();
        return done;
    }
};
}  // namespace

void open_grid_update(App* app) {
    auto* dlg = new ProgressDialog(app, "Update grids from POTA parks");
    CallbookDB* cb = app->cb.get();
    using R = std::shared_ptr<std::map<Str, ParkInfo>>;
    run_bg<R>(
        [dlg, cb]() {
            StatusFn st = [dlg](const Str& m) { post([dlg, m]() { dlg->set_status(m); }); };
            ProgressFn pr = [dlg](int64_t d, int64_t t) { post([dlg, d, t]() { dlg->set_progress(d, t); }); };
            refresh_pota_parks(*cb, st, pr, &dlg->cancel);
            return std::make_shared<std::map<Str, ParkInfo>>(all_pota_parks(*cb));
        },
        [app, dlg](R parks) {
            bool stop = dlg->cancel;
            dlg->finish();
            if (stop) return;
            Scan s = scan_log(*app->log, *parks);
            if (s.changes.empty()) {
                info(app, s.with_park ? "Every grid already matches its POTA park." : "No contact in the log has a POTA park.");
                return;
            }
            GridWindow w(app, std::move(s));
            w.run_modal();
        },
        [app, dlg](const Str& e) {
            bool stop = dlg->cancel;
            dlg->finish();
            if (!stop) error(app, "Could not get the list of POTA parks:\n" + e);
        });
}
