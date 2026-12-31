#include "app.h"
#include "formlayout.h"
#include "undo.h"
#include "clusters.h"
#include "adif.h"
#include "backup.h"
#include "mapview.h"
#include "qsl.h"
#include "net.h"
#include "gps.h"
#include <shlwapi.h>
#include <regex>
#include <algorithm>
#include <cmath>

using namespace ui;

namespace {
const COLORREF GREY = RGB(0x66, 0x66, 0x66);

// Tab strip + overlapping pages (each page a Grid in the same cell; only the selected one is shown)
struct Pages {
    HWND tabs = nullptr;
    std::vector<Grid*> pages;
    void select(int i) {
        if (tabs) TabCtrl_SetCurSel(tabs, i);
        for (size_t k = 0; k < pages.size(); k++) pages[k]->show((int)k == i);
    }
};
Pages make_pages(Window* w, Grid* g, int row, const StrVec& names) {
    Pages p;
    p.tabs = w->tabs(names, nullptr);
    g->add(p.tabs, row, 0, S(200), S(26), EW);
    for (size_t i = 0; i < names.size(); i++) {
        Grid* pg = g->add_grid(row + 1, 0, NSEW, 1, 1, {S(4), S(8), S(4), S(4)});
        p.pages.push_back(pg);
    }
    return p;
}
void hook_pages(Window* w, Pages* p) {
    HWND t = p->tabs;
    w->on_notify(t, [p, t](NMHDR* n) -> LRESULT {
        if (n->code == TCN_SELCHANGE) p->select(TabCtrl_GetCurSel(t));
        return 0;
    });
}
HWND add_label(Window* w, Grid* g, int r, int c, const Str& t, int sticky = E_, HFONT f = nullptr, Pad pad = {0, 0, S(6), 0}) {
    HWND h = w->label(t, f);
    g->add(h, r, c, text_w(t, f) + S(4), edit_h(), sticky, 1, 1, pad);
    SetWindowLongW(h, GWL_STYLE, GetWindowLongW(h, GWL_STYLE) | SS_CENTERIMAGE | (sticky == E_ ? SS_RIGHT : 0));
    return h;
}
HWND hint(Window* w, Grid* g, int r, int c, const Str& t, int span = 1, int width = 0) {
    HWND h = w->label(t, f_small);
    w->color(h, GREY);
    int tw = width ? width : text_w(t, f_small) + S(4);
    int lines = width ? std::max(1, (text_w(t, f_small) + width - 1) / width) : 1;
    g->add(h, r, c, tw, line_h(f_small) * lines + S(4), W_, span, 1, {S(6), 0, 0, 0});
    if (!width) SetWindowLongW(h, GWL_STYLE, GetWindowLongW(h, GWL_STYLE) | SS_CENTERIMAGE);
    return h;
}
Str json_list(const StrVec& v) { return Json::from(v).dump(); }
}  // namespace
void fit_window(Window* w) {
    SIZE need = w->root.measure();
    RECT cr;
    GetClientRect(w->hwnd, &cr);
    int cx = std::max<int>(need.cx, cr.right), cy = std::max<int>(need.cy, cr.bottom);
    if (cx == cr.right && cy == cr.bottom) return;
    RECT wr{0, 0, cx, cy};
    AdjustWindowRectEx(&wr, GetWindowLongW(w->hwnd, GWL_STYLE), GetMenu(w->hwnd) != nullptr, GetWindowLongW(w->hwnd, GWL_EXSTYLE));
    SetWindowPos(w->hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
    if (HWND o = GetWindow(w->hwnd, GW_OWNER)) if (Window* ow = Window::from(o)) w->center_on(ow);
}

// ====================================================================== QSO editor
class QSOEditor : public Window {
public:
    QSOEditor(App* app, long long id) : app_(app), id_(id) {
        auto oq = app->log->get_qso(id);
        if (!oq) { destroy_later(); return; }
        q_ = *oq;
        create("Edit QSO - " + u::get(q_, "call") + " " + fmt_date(u::get(q_, "qso_date")), 780, 600, app, true, true, 600, 420);
        root.margin = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        StrVec groups;
        for (auto& f : QSO_FIELDS) if (std::find(groups.begin(), groups.end(), f.group) == groups.end()) groups.push_back(f.group);
        pages_ = make_pages(this, &root, 0, groups);
        for (size_t gi = 0; gi < groups.size(); gi++) {
            Grid* pg = pages_.pages[gi];
            pg->vgap = S(3);
            std::vector<const FieldDef*> fields;
            for (auto& f : QSO_FIELDS) if (f.group == groups[gi]) fields.push_back(&f);
            if (groups[gi] == "Programs") {   // theirs on the left, mine beside it on the right
                std::vector<const FieldDef*> pairs;
                for (const char* c : {"pota_ref", "sota_ref", "wwff_ref", "iota"})
                    for (const Str& col : {Str(c), "my_" + Str(c)}) {
                        auto it = std::find_if(fields.begin(), fields.end(), [&](auto* f) { return col == f->col; });
                        pairs.push_back(it == fields.end() ? nullptr : *it);   // there is no My IOTA
                    }
                fields = pairs;
            }
            if (groups[gi] == "Notes") {
                pg->col_weight(0, 1);
                int r = 0;
                for (auto* f : fields) {
                    HWND l = label(f->label);
                    pg->add(l, r++, 0, text_w(f->label), line_h(), W_);
                    HWND m = memo(u::get(q_, f->col), false);
                    texts_[f->col] = m;
                    pg->add(m, r, 0, S(500), line_h() * (f->col == "notes" ? 8 : 3) + S(8), f->col == "notes" ? NSEW : EW, 1, 1, {0, 0, 0, S(8)});
                    if (f->col == "notes") pg->row_weight(r, 1);
                    r++;
                }
                continue;
            }
            pg->col_weight(1, 1);
            pg->col_weight(3, 1);
            for (size_t i = 0; i < fields.size(); i++) {
                int r = (int)i / 2, c = (int)i % 2;
                if (!fields[i]) continue;
                add_label(this, pg, r, c * 2, field_label(fields[i]->col, fields[i]->label), E_, nullptr, {c ? S(8) : 0, 0, S(4), 0});
                HWND e = edit(field_shown(fields[i]->col, u::get(q_, fields[i]->col)), Str(fields[i]->col) == "call" ? ES_UPPERCASE : 0);
                vars_[fields[i]->col] = e;
                pg->add(e, r, c * 2 + 1, edit_w(30), edit_h(), EW);
            }
        }
        HWND h = label("Dates are " + date_hint() + ", times HHMMSS (UTC). Mode/submode use ADIF names (e.g. MFSK / FT4).", f_small);
        color(h, GREY);
        root.add(h, 2, 0, S(600), line_h(f_small) + S(4), EW, 1, 1, {S(2), S(4), 0, 0});
        Grid* b = root.add_grid(3, 0, EW, 1, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        int bh = button_h();
        auto btn = [&](int c, const Str& t, std::function<void()> fn, bool big = false, int st = W_) {
            HWND x = button(t, fn, big);
            b->add(x, 0, c, button_w(t) + (big ? S(16) : 0), bh + (big ? S(4) : 0), st);
        };
        btn(0, "Map", [this]() { map(); });
        btn(1, "Fill blanks from lookup", [this]() { fill(); });
        const Str up = u::get(q_, "qrzcom_qso_upload_status");
        if (up != "Y" && up != "M") btn(2, "Save & upload to QRZ", [this]() { save_upload(); });   // a contact goes there once
        b->col_weight(3, 1);
        btn(4, "Cancel", [this]() { close(); }, false, E_);
        btn(5, "Save", [this]() { save(true); }, true, E_);
        hook_pages(this, &pages_);
        pages_.select(0);
        fit_window(this);
        destroy_later();
        show();
    }
private:
    App* app_;
    long long id_;
    Row q_;
    Pages pages_;
    std::map<Str, HWND> vars_, texts_;
    Row values() {
        Row d;
        for (auto& [k, h] : vars_) {   // as the log keeps them; what was not touched stays exactly as it was
            Str t = u::trim(text(h));
            const Str was = u::get(q_, k);
            if (is_date_field(k)) t = t == field_shown(k, was) ? was : parse_date(t).empty() ? t : parse_date(t);
            else if (is_freq_field(k)) t = freq_typed(t, was);
            d[k] = t;
        }
        for (auto& [k, h] : texts_) d[k] = u::trim(u::replace_all(text(h), "\r\n", "\n"));
        if (!u::get(d, "freq").empty() && u::get(d, "band").empty()) d["band"] = freq_to_band(d["freq"]);
        return d;
    }
    bool save(bool close_after) {
        Row d = values();
        if (u::get(d, "call").empty() || parse_date(u::get(d, "qso_date")).empty() || parse_time(u::get(d, "time_on")).empty()) {
            warn(this, "Call, a valid date (" + date_hint() + ") and time on (HHMM[SS]) are required.");
            return false;
        }
        d["qso_date"] = parse_date(d["qso_date"]);
        d["time_on"] = parse_time(d["time_on"]);
        auto my = grid_to_latlon(u::get(app_->settings, "my_gridsquare"));
        if (!u::get(d, "gridsquare").empty() && d["gridsquare"] != u::get(q_, "gridsquare")) {
            if (auto ll = grid_to_latlon(d["gridsquare"])) {
                d["lat"] = u::fmt("%.5f", ll->lat);
                d["lon"] = u::fmt("%.5f", ll->lon);
                if (my) d["distance"] = u::fmt("%.0f", path_info(my->lat, my->lon, ll->lat, ll->lon).dist_km);
            }
        }
        bool changed = false;
        for (auto& [k, v] : d) {
            if (k == "qrzcom_qso_upload_status" || k == "qrzcom_qso_upload_date" || k == "qrz_logid") continue;
            if (v != u::get(q_, k)) { changed = true; break; }
        }
        if (changed && u::get(q_, "qrzcom_qso_upload_status") == "Y" && u::get(d, "qrzcom_qso_upload_status") == "Y")
            d["qrzcom_qso_upload_status"] = "M";   // modified since upload
        auto on_qrz = [](const Row& q) { const Str s = u::get(q, "qrzcom_qso_upload_status"); return s == "Y" || s == "M"; };
        if (auto now = app_->log->get_qso(id_); now && on_qrz(*now) && !on_qrz(q_)) {   // it was uploaded while this window was open
            for (auto k : {"qrzcom_qso_upload_status", "qrzcom_qso_upload_date", "qrz_logid"}) d[k] = u::get(*now, k);
            if (changed) d["qrzcom_qso_upload_status"] = "M";
        }
        if (changed) {
            undo::save(app_->log->cfg->conn(), *app_->log, "log", "edit of " + u::get(q_, "call"), {id_}, false);
            app_->undo_changed();
        }
        app_->log->update_qso(id_, d);
        app_->refresh_log();
        if (close_after) close();
        return true;
    }
    void save_upload() {
        if (!save(false)) return;
        if (u::get(app_->settings, "qrz_logbook_key").empty()) {
            info(this, "Set your QRZ Logbook API key in Settings first.");
            return;
        }
        App* app = app_;
        long long id = id_;
        app->set_selection(id);
        close();
        app->upload_qrz("selected", {id});
    }
    void map() {
        Row d = values();
        double lat, lon;
        bool approx;
        if (!qso_location(d, app_->resolver.get(), lat, lon, approx)) {
            info(this, "No location known for this QSO.");
            return;
        }
        d["lat"] = u::fmt("%.6f", lat);
        d["lon"] = u::fmt("%.6f", lon);
        app_->show_contact_map(d, approx);
    }
    void fill() {
        Str call = text(vars_["call"]);
        App* app = app_;
        HWND me = hwnd;
        using R = std::pair<Row, StrVec>;
        run_bg<R>([app, call]() { StrVec e; Row r = app->lookup_now(call, e); return R{r, e}; },
                  [this, me](R r) {
                      if (!IsWindow(me) || Window::from(me) != this) return;
                      int n = 0;
                      for (auto k : {"name", "qth", "address", "state", "cnty", "country", "dxcc", "cont", "cqz", "ituz",
                                     "gridsquare", "email", "iota", "qsl_via"}) {
                          if (!u::get(r.first, k).empty() && vars_.count(k) && text(vars_[k]).empty()) {
                              set_text(vars_[k], r.first[k]);
                              n++;
                          }
                      }
                      info(this, "Filled " + std::to_string(n) + " field(s)." + (r.second.empty() ? "" : "\n" + u::join(r.second, "\n")));
                  });
    }
};
void open_qso_editor(App* app, long long id) { new QSOEditor(app, id); }

// ====================================================================== one DX cluster of the list
class ClusterDialog : public Window {
public:
    ClusterNode node;
    // taken: the names of the other clusters; st: for the callsign used when none is entered here
    ClusterDialog(Window* owner, const ClusterNode& n, StrVec taken, const Settings& st, bool adding)
        : node(n), taken_(std::move(taken)), st_(st) {
        create(adding ? "Add DX cluster" : "Edit DX cluster", 620, 420, owner, false, true);
        root.margin = S(12);
        root.col_weight(1, 1);
        int r = 0;
        auto row = [&](const Str& t, HWND h, int w, const Str& hnt) {
            root.add(label(t, nullptr, SS_CENTERIMAGE), r, 0, text_w(t) + S(12), edit_h(), W_);
            Grid* g = root.add_grid(r++, 1, EW, 1, 1, {0, S(3), 0, S(3)});
            g->hgap = S(8);
            g->add(h, 0, 0, w, edit_h(), W_);
            if (!hnt.empty()) {
                HWND x = label(hnt, f_small, SS_CENTERIMAGE | SS_NOPREFIX);
                color(x, GREY);
                g->add(x, 0, 1, text_w(hnt, f_small) + S(6), edit_h(), W_);
            }
        };
        name_ = edit(n.name);
        SendMessageW(name_, EM_LIMITTEXT, 24, 0);
        row("Name", name_, edit_w(18), "as it should appear in lists, for example VE7CC-1");
        host_ = edit(n.host);
        row("Address", host_, edit_w(28), "for example dxc.ve7cc.net");
        port_ = edit(std::to_string(n.port), ES_NUMBER);
        SendMessageW(port_, EM_LIMITTEXT, 5, 0);
        row("Port", port_, edit_w(7), "usually 7300, 7373, 8000 or 23");
        soft_ = combo({"DXSpider", "CC Cluster", "AR-Cluster", "Other"}, false, n.software.empty() ? Str("Other") : n.software);
        row("Software", soft_, edit_w(12) + S(18), "sets the skimmer command; Other sends none");
        Str mine = cluster_login(ClusterNode(), st);
        call_ = edit(n.call, ES_UPPERCASE);
        SendMessageW(call_, EM_LIMITTEXT, 14, 0);
        row("Log in as", call_, edit_w(12), "blank = " + (mine.empty() ? Str("your callsign") : mine) + "; add -1 if another program uses this cluster");
        pass_ = edit(n.password, ES_PASSWORD);
        row("Password", pass_, edit_w(18), "only if the cluster asks for one; most do not");
        cmds_ = edit(n.commands);
        row("Commands", cmds_, edit_w(28), "sent after login, separated by ;  for example set/ft8");
        notes_ = edit(n.notes);
        row("Location / notes", notes_, edit_w(52), "");
        on_ = check("Turned on: stay connected while DX spots are shown", n.on);
        root.add(on_, r++, 1, S(420), edit_h(), W_, 1, 1, {0, S(4), 0, 0});
        skim_ = check("Show automatic skimmer spots (computer-heard CW, RTTY and FT8; there can be very many)", n.skimmer);
        root.add(skim_, r++, 1, text_w("Show automatic skimmer spots (computer-heard CW, RTTY and FT8; there can be very many)") + S(28), edit_h(), W_);
        msg_ = label("", nullptr, SS_NOPREFIX);
        root.add(msg_, r++, 0, S(560), line_h() * 2 + S(4), EW, 2, 1, {0, S(8), 0, 0});
        Grid* b = root.add_grid(r++, 0, EW, 2, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        test_ = button("Test connection", [this]() { test(); });
        b->add(test_, 0, 0, button_w("Test connection"), button_h(), W_);
        b->col_weight(1, 1);
        b->add(button("Cancel", [this]() { close(0); }), 0, 2, button_w("Cancel"), button_h(), E_);
        b->add(button("OK", [this]() { ok(); }, true), 0, 3, button_w("OK") + S(24), button_h() + S(4), E_);
        on_enter = [this]() { ok(); };
        SIZE need = root.measure();
        RECT wr{0, 0, need.cx, need.cy};
        AdjustWindowRectEx(&wr, GetWindowLongW(hwnd, GWL_STYLE), FALSE, GetWindowLongW(hwnd, GWL_EXSTYLE));
        SetWindowPos(hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
        center_on(owner);
    }
    ~ClusterDialog() { *alive_ = false; }

private:
    StrVec taken_;
    Settings st_;
    HWND name_, host_, port_, soft_, call_, pass_, cmds_, notes_, on_, skim_, msg_, test_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    bool take() {
        ClusterNode n;
        n.name = u::trim(text(name_));
        n.host = u::lower(u::replace_all(u::trim(text(host_)), "telnet://", ""));
        Str port = u::trim(text(port_));
        size_t c = n.host.find(':');   // host:port pasted into the address
        if (c != Str::npos && n.host.find(':', c + 1) == Str::npos) { port = n.host.substr(c + 1); n.host.resize(c); set_text(host_, n.host); set_text(port_, port); }
        auto bad = [&](const Str& m, HWND h) { warn(this, m); SetFocus(h); return false; };
        if (n.name.empty()) return bad("Enter a name for the cluster.", name_);
        for (auto& t : taken_) if (u::lower(t) == u::lower(n.name)) return bad("The list already has a cluster named " + t + ".", name_);
        static const std::regex hostre("^[a-z0-9]([a-z0-9.\\-]*[a-z0-9])?$");
        if (!std::regex_match(n.host, hostre)) return bad("Enter the cluster's address, for example dxc.ve7cc.net.", host_);
        n.port = u::is_digits(port) ? (int)u::to_int(port).value_or(0) : 0;
        if (n.port < 1 || n.port > 65535) return bad("The port must be a number from 1 to 65535, for example 7300.", port_);
        n.call = u::upper(u::trim(text(call_)));
        static const std::regex callre("^[A-Z0-9/]{3,}(-[0-9]{1,2})?$");
        if (!n.call.empty() && !std::regex_match(n.call, callre)) return bad("Log in as: enter a callsign, for example AD8MP or AD8MP-1.", call_);
        n.software = combo_text(soft_);
        n.password = text(pass_);
        n.commands = u::trim(text(cmds_));
        n.notes = u::trim(text(notes_));
        n.on = checked(on_);
        n.skimmer = checked(skim_);
        node = n;
        return true;
    }
    void ok() { if (take()) close(1); }
    void test() {
        if (!take()) return;
        Str login = cluster_login(node, st_);
        ui::enable(test_, false);
        set_text(msg_, "Connecting to " + node.host + ":" + std::to_string(node.port) + " as " + login + "...");
        ClusterNode n = node;
        auto alive = alive_;
        run_bg<Str>([n, login]() { return cluster_test(n, login); },
                    [this, alive, login](Str e) {
                        if (!*alive) return;
                        ui::enable(test_, true);
                        set_text(msg_, e.empty() ? "It works: logged in as " + login + "." : "Not connected: " + e);
                    });
    }
};

// ====================================================================== settings
class SettingsDialog : public Window {
public:
    SettingsDialog(App* app, int tab) : app_(app), s_(app->settings) {
        create("Settings", 760, 640, app, true, true, 640, 560);
        root.margin = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        pages_ = make_pages(this, &root, 0, {"Station", "Online Data", "Rig control", "Backup", "Tab order", "Carry forward", "Spotting", "External Logging",
                                                 "Downloads", "Dups"});
        build_station(pages_.pages[0]);
        build_qrz(pages_.pages[1]);
        build_rig(pages_.pages[2]);
        build_backup(pages_.pages[3]);
        build_tab_order(pages_.pages[4]);
        build_carry(pages_.pages[5]);
        build_spotting(pages_.pages[6]);
        build_wsjtx(pages_.pages[7]);
        build_downloads(pages_.pages[8]);
        build_dups(pages_.pages[9]);
        Grid* b = root.add_grid(2, 0, EW, 1, 1, {0, S(8), 0, 0});
        b->hgap = S(6);
        b->col_weight(0, 1);
        HWND c = button("Cancel", [this]() { cancel(); });
        b->add(c, 0, 1, button_w("Cancel"), button_h(), E_);
        HWND sv = button("Save", [this]() { save(); }, true);
        b->add(sv, 0, 2, button_w("Save") + S(16), button_h() + S(4), E_);
        on_close = [this]() { cancel(); return false; };
        hook_pages(this, &pages_);
        pages_.select(tab);
        iface_changed();
        fit_window(this);
        SendMessageW(lb_, LB_SETTOPINDEX, 0, 0);   // it was filled before it had its real size
        ListView_EnsureVisible(clv_.hwnd, 0, FALSE);
    }
    bool pre_translate(MSG& m) override {
        if (m.hwnd == lb_ && m.message == WM_SYSKEYDOWN && (m.wParam == VK_UP || m.wParam == VK_DOWN)) {
            tab_move(m.wParam == VK_UP ? -1 : 1);
            return true;
        }
        if (m.hwnd == lb_ && m.message == WM_KEYDOWN && m.wParam == VK_SPACE) { tab_toggle(); return true; }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_DEVICECHANGE && gps_)   // a GPS plugged in or out. Its COM port is there a moment later
            after(1000, [this]() { if (!gps_busy_) ui::enable(gps_, !gps_port().empty()); });
        if (msg == WM_MEASUREITEM && ((MEASUREITEMSTRUCT*)lp)->CtlType == ODT_LISTBOX) {
            ((MEASUREITEMSTRUCT*)lp)->itemHeight = line_h(f_mono_big) + S(4);
            return TRUE;
        }
        if (msg == WM_DRAWITEM && lb_ && ((DRAWITEMSTRUCT*)lp)->hwndItem == lb_) {
            auto* d = (DRAWITEMSTRUCT*)lp;
            if (d->itemID == (UINT)-1) return TRUE;
            bool sel = d->itemState & ODS_SELECTED;
            FillRect(d->hDC, &d->rcItem, brush(sel ? RGB(0x1f, 0x5f, 0xae) : theme.box));
            wchar_t buf[256];
            int n = (int)SendMessageW(lb_, LB_GETTEXT, d->itemID, (LPARAM)buf);
            bool skipped = d->itemID < tab_order_.size() && tab_skip_.count(tab_order_[d->itemID]);
            SetBkMode(d->hDC, TRANSPARENT);
            SetTextColor(d->hDC, sel ? RGB(255, 255, 255) : skipped ? RGB(0x99, 0x99, 0x99) : theme.text);
            HGDIOBJ of = SelectObject(d->hDC, f_mono_big);
            RECT r = d->rcItem;
            r.left += S(4);
            DrawTextW(d->hDC, buf, n, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            SelectObject(d->hDC, of);
            return TRUE;
        }
        return Window::handle(msg, wp, lp);
    }
private:
    App* app_;
    Settings s_;
    StrVec tab_order_;
    std::set<Str> tab_skip_;
    HWND lb_ = nullptr, tabset_ = nullptr, myqrz_ = nullptr, gps_ = nullptr, gps_hint_ = nullptr;
    bool gps_busy_ = false;
    std::vector<std::pair<Str, HWND>> carry_;
    StrVec carry_other_;
    Pages pages_;
    std::map<Str, HWND> v_;
    HWND wsjtx_on_ = nullptr, wsjtx_fill_ = nullptr, wsjtx_spots_ = nullptr;
    std::map<Str, HWND> url_;          // Downloads tab: key -> address box
    HWND url_check_ = nullptr, url_result_ = nullptr;
    HWND dup_band_ = nullptr, dup_mode_ = nullptr;
    HWND auto_, live_, iface_, port_cb_, maxp_hint_, note_, test_result_, rate_;
    HWND dtr_, rts_, pwr_, meters_, logmeas_, bk_start_, bk_stop_, bk_adif_, bk_last_;
    Grid *cat_grid_ = nullptr, *net_grid_ = nullptr;
    std::map<Str, Str> port_desc_;

    HWND row(Grid* g, int r, const Str& lab, const Str& key, bool password = false, int width = 34, const Str& hnt = "") {
        add_label(this, g, r, 0, lab);
        HWND e = edit(u::get(s_, key), password ? ES_PASSWORD : key == "station_callsign" || key == "operator" ? ES_UPPERCASE : 0);
        v_[key] = e;
        g->add(e, r, 1, edit_w(width), edit_h(), EW, 1, 1, {0, S(4), 0, S(4)});
        if (!hnt.empty()) hint(this, g, r, 2, hnt);
        return e;
    }
    void build_station(Grid* p) {
        p->col_weight(1, 1);
        row(p, 0, "Station callsign", "station_callsign");
        row(p, 1, "Operator (if different)", "operator");
        row(p, 2, "Operator initials", "op_initials", false, 6, "fills the Op box on each contact logged on this computer");
        row(p, 3, "My name", "my_name");
        myqrz_ = button("Fill from QRZ", [this]() { fill_station(); });
        p->add(myqrz_, 3, 2, button_w("Fill from QRZ"), button_h(), W_, 1, 1, {S(6), 0, 0, 0});
        row(p, 4, "Street", "my_street", false, 34, "Name and address are printed on QSL cards");
        row(p, 5, "City", "my_city");
        add_label(this, p, 6, 0, "State / province");
        Grid* sz = p->add_grid(6, 1, EW, 1, 1, {0, S(4), 0, S(4)});
        sz->col_weight(0, 1);
        HWND st = edit(u::get(s_, "my_state"));
        v_["my_state"] = st;
        sz->add(st, 0, 0, edit_w(16), edit_h(), EW);
        HWND zl = label("ZIP / postal code", nullptr, SS_CENTERIMAGE);
        sz->add(zl, 0, 1, text_w("ZIP / postal code") + S(4), edit_h(), W_, 1, 1, {S(10), 0, S(6), 0});
        HWND zp = edit(u::get(s_, "my_zip"));
        v_["my_zip"] = zp;
        sz->add(zp, 0, 2, edit_w(10), edit_h(), W_);
        row(p, 7, "My county", "my_cnty");
        row(p, 8, "My grid square", "my_gridsquare", false, 34, "e.g. FN31pr - used for distance/bearing");
        add_label(this, p, 9, 0, "Latitude, longitude");
        Grid* ll = p->add_grid(9, 1, EW, 1, 1, {0, S(4), 0, S(4)});
        ll->col_weight(0, 1);
        HWND le = edit(u::get(s_, "station_latlon"));
        v_["station_latlon"] = le;
        ll->add(le, 0, 0, edit_w(22), edit_h(), EW);
        gps_ = button("From GPS", [this]() { from_gps(); });
        ll->add(gps_, 0, 1, button_w("From GPS"), button_h(), W_, 1, 1, {S(6), 0, 0, 0});
        gps_hint_ = hint(this, p, 9, 2, LATLON_HINT);
        ui::enable(gps_, !gps_port().empty());
        row(p, 10, "My rig", "my_rig");
        row(p, 11, "My antenna", "my_antenna");
        row(p, 12, "Default power (W)", "tx_pwr");
        add_label(this, p, 13, 0, "Distance units");
        HWND un = combo({"mi", "km"}, false, u::get(s_, "units", "mi"));
        v_["units"] = un;
        p->add(un, 13, 1, edit_w(6) + S(18), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        auto_ = check("Look up callsigns automatically while typing", u::get(s_, "auto_lookup") == "1");
        p->add(auto_, 14, 1, text_w("Look up callsigns automatically while typing") + S(26), edit_h(), W_, 1, 1, {0, S(6), 0, S(6)});
        p->row_weight(15, 1);
    }
    // The position of a GPS receiver and its grid square. Nothing is stored until Save.
    static constexpr const char* LATLON_HINT = "e.g. 41.714981, -72.727245 (right-click your house in a map)";
    void from_gps() {
        const Str port = gps_port();
        if (port.empty()) { ui::enable(gps_, false); return; }
        gps_busy_ = true;
        ui::enable(gps_, false);
        set_text(gps_hint_, "Reading the GPS. This can take a minute...");
        HWND me = hwnd;
        auto done = [this, me]() {
            if (!IsWindow(me) || Window::from(me) != this) return false;   // Settings was closed meanwhile
            gps_busy_ = false;
            ui::enable(gps_, !gps_port().empty());
            set_text(gps_hint_, LATLON_HINT);
            return true;
        };
        run_bg<GpsFix>([port, me]() { return read_gps(port, [me]() { return !IsWindow(me); }); },
            [this, done](GpsFix f) {
                if (!done()) return;
                set_text(v_["station_latlon"], u::fmt("%.6f, %.6f", f.lat, f.lon));
                set_text(v_["my_gridsquare"], latlon_to_grid(f.lat, f.lon));
                set_text(gps_hint_, u::fmt("From the GPS, with %d satellites. Press Save to keep it.", f.satellites));
            },
            [this, done](const Str& e) {
                if (!done()) return;
                warn(this, u::contains(e, "in use") ? e + ".\n\nClose the program that uses the GPS, such as a clock program or u-center, and try again." : e);
            });
    }
    // My own name and address from QRZ.com (else the offline callbook). Nothing is stored until Save.
    void fill_station() {
        Str call = u::upper(u::trim(text(v_["station_callsign"])));
        if (call.empty()) { warn(this, "Enter your station callsign first."); return; }
        Str user = u::trim(text(v_["qrz_user"])), pass = u::trim(text(v_["qrz_password"]));
        ui::enable(myqrz_, false);
        set_text(myqrz_, "Looking up...");
        HWND me = hwnd;
        App* app = app_;
        run_bg<std::pair<Row, Str>>(
            [app, call, user, pass]() { return qsl_address_lookup(app, call, std::make_shared<QRZLookup>(user, pass), !user.empty() && !pass.empty()); },
            [this, me](std::pair<Row, Str> r) {
                if (!IsWindow(me)) return;   // Settings was closed meanwhile
                ui::enable(myqrz_, true);
                set_text(myqrz_, "Fill from QRZ");
                static const std::pair<const char*, const char*> map[] = {{"name", "my_name"}, {"street", "my_street"},
                                                                          {"city", "my_city"}, {"state", "my_state"}, {"zip", "my_zip"}};
                bool any = false;
                for (auto& [from, to] : map)
                    if (!u::get(r.first, from).empty()) { set_text(v_[to], u::get(r.first, from)); any = true; }
                if (!any) warn(this, "No name or address was found." + (r.second.empty() ? Str() : "\n\n" + r.second));
            });
    }
    void build_qrz(Grid* p) {
        p->col_weight(1, 1);
        HWND t1 = label("QRZ.com XML callsign lookup", f_bold);
        p->add(t1, 0, 0, text_w("QRZ.com XML callsign lookup", f_bold), line_h(f_bold) + S(4), W_, 3);
        row(p, 1, "QRZ username", "qrz_user");
        row(p, 2, "QRZ password", "qrz_password", true);
        hint(this, p, 3, 1, "Full details need a QRZ XML subscription.");
        HWND t3 = label("HamQTH.com callsign lookup (free account at hamqth.com)", f_bold);
        p->add(t3, 4, 0, text_w("HamQTH.com callsign lookup (free account at hamqth.com)", f_bold), line_h(f_bold) + S(4), W_, 3, 1,
               {0, S(8), 0, 0});
        row(p, 5, "HamQTH username", "hamqth_user");
        row(p, 6, "HamQTH password", "hamqth_password", true);
        HWND lm = button("Lookup methods...", [this]() { open_lookup_methods(app_, this); });
        p->add(lm, 7, 1, button_w("Lookup methods..."), button_h(), W_, 1, 1, {0, S(4), 0, 0});
        hint(this, p, 7, 2, "turn each lookup on or off, and set the order");
        HWND sep = separator();
        p->add(sep, 8, 0, S(400), S(2), EW, 3, 1, {0, S(10), 0, S(10)});
        HWND t2 = label("QRZ Logbook (upload / download QSOs)", f_bold);
        p->add(t2, 9, 0, text_w("QRZ Logbook (upload / download QSOs)", f_bold), line_h(f_bold) + S(4), W_, 3);
        row(p, 10, "Logbook API key", "qrz_logbook_key", false, 34, "QRZ.com > Logbook > Settings");
        live_ = check("Upload each new QSO to QRZ Logbook as it is logged", u::get(s_, "qrz_upload_live") == "1");
        p->add(live_, 11, 1, text_w("Upload each new QSO to QRZ Logbook as it is logged") + S(26), edit_h(), W_, 2);
        HWND t4 = label("eQSL.cc (upload your log, download the cards in your inbox)", f_bold);
        p->add(t4, 12, 0, text_w("eQSL.cc (upload your log, download the cards in your inbox)", f_bold), line_h(f_bold) + S(4), W_, 3, 1,
               {0, S(10), 0, 0});
        row(p, 13, "eQSL username", "eqsl_user");
        row(p, 14, "eQSL password", "eqsl_password", true);
        row(p, 15, "QTH nickname", "eqsl_qth", false, 20, "only if your eQSL account has several QTHs");
        HWND n = label("Credentials are stored on this computer in data\\config.db (not encrypted).", f_small);
        color(n, GREY);
        p->add(n, 16, 0, S(500), line_h(f_small) + S(4), W_, 3, 1, {0, S(10), 0, 0});
        p->row_weight(17, 1);
    }
    // ---------------------------------------------------------------- rig page
    static const std::vector<std::pair<Str, Str>>& IFACES() {
        static const std::vector<std::pair<Str, Str>> v = {{"None", "none"}, {"Direct CAT (USB / serial port)", "cat"},
                                                           {"flrig (network)", "flrig"}, {"hamlib rigctld (network)", "rigctld"}};
        return v;
    }
    static const std::vector<std::pair<Str, int>>& RATES() {
        static const std::vector<std::pair<Str, int>> v = {{"0.5 sec", 500}, {"1 sec", 1000}, {"1.5 sec", 1500}, {"2 sec", 2000},
                                                           {"3 sec", 3000}, {"4 sec", 4000}, {"5 sec", 5000}};
        return v;
    }
    void build_rig(Grid* p) {
        p->col_weight(1, 1);
        Str rt = u::get(s_, "rig_type", "none");
        Str il = "None";
        StrVec inames;
        for (auto& [k, v] : IFACES()) { inames.push_back(k); if (v == rt) il = k; }
        add_label(this, p, 0, 0, "Interface");
        iface_ = combo(inames, false, il, [this]() { iface_changed(); });
        p->add(iface_, 0, 1, edit_w(32) + S(18), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        // direct CAT
        HWND fb = group(" Direct CAT ");
        Grid* f = cat_grid_ = p->add_group(fb, 1, 0, EW, 3, 1, {0, S(6), 0, S(6)});
        f->col_weight(1, 1);
        f->vgap = S(3);
        add_label(this, f, 0, 0, "Radio");
        if (u::get(s_, "cat_model").empty()) s_["cat_model"] = "Icom IC-7300MKII";
        StrVec radios;
        for (auto& r : RADIOS) radios.push_back(r.name);
        std::sort(radios.begin(), radios.end(), [](const Str& a, const Str& b) { return StrCmpLogicalW(u::W(a).c_str(), u::W(b).c_str()) < 0; });   // by make, then model; 706 before 7000
        HWND mc = combo(radios, false, u::get(s_, "cat_model"), [this]() { model_changed(true); });
        v_["cat_model"] = mc;
        f->add(mc, 0, 1, edit_w(44) + S(18), edit_h(), W_, 2);
        add_label(this, f, 1, 0, "COM port");
        port_cb_ = combo({}, true, u::get(s_, "cat_port"));
        v_["cat_port"] = port_cb_;
        f->add(port_cb_, 1, 1, edit_w(44) + S(18), edit_h(), W_);
        HWND rf = button("Refresh", [this]() { refresh_ports(); });
        f->add(rf, 1, 2, button_w("Refresh"), button_h(), W_, 1, 1, {S(4), 0, 0, 0});
        add_label(this, f, 2, 0, "Baud rate");
        StrVec bauds;
        for (int b : BAUD_RATES) bauds.push_back(std::to_string(b));
        HWND bc = combo(bauds, true, u::get(s_, "cat_baud"));
        v_["cat_baud"] = bc;
        f->add(bc, 2, 1, edit_w(10) + S(18), edit_h(), W_);
        add_label(this, f, 3, 0, "CI-V address (hex)");
        Grid* cf = f->add_grid(3, 1, W_, 2);
        cf->hgap = S(6);
        HWND civ = edit(u::get(s_, "cat_civ"));
        v_["cat_civ"] = civ;
        cf->add(civ, 0, 0, edit_w(6), edit_h(), W_);
        HWND det = button("Detect", [this]() { detect_civ(); });
        cf->add(det, 0, 1, button_w("Detect"), button_h(), W_);
        hint(this, cf, 0, 2, "(Icom / Xiegu only)");
        add_label(this, f, 4, 0, "Stop bits");
        HWND sb = combo({"1", "2"}, false, u::get(s_, "cat_stopbits"));
        v_["cat_stopbits"] = sb;
        f->add(sb, 4, 1, edit_w(4) + S(18), edit_h(), W_);
        add_label(this, f, 5, 0, "Max power (W)");
        Grid* mp = f->add_grid(5, 1, W_, 2);
        HWND mpe = edit(u::get(s_, "cat_max_power"));
        v_["cat_max_power"] = mpe;
        mp->add(mpe, 0, 0, edit_w(6), edit_h(), W_);
        maxp_hint_ = hint(this, mp, 0, 1, "", 1, S(420));
        Grid* ck = f->add_grid(6, 1, W_, 2);
        ck->hgap = S(10);
        dtr_ = check("Assert DTR", u::get(s_, "cat_dtr") == "1");
        rts_ = check("Assert RTS", u::get(s_, "cat_rts") == "1");
        ck->add(dtr_, 0, 0, text_w("Assert DTR") + S(26), edit_h(), W_);
        ck->add(rts_, 0, 1, text_w("Assert RTS") + S(26), edit_h(), W_);
        Grid* ck2 = f->add_grid(7, 1, W_, 2);
        ck2->hgap = S(10);
        pwr_ = check("Read power setting", u::get(s_, "cat_read_pwr", "1") != "0");
        meters_ = check("Read meters: TX/RX, output power, SWR, S-meter (Icom CI-V)", u::get(s_, "cat_meters", "1") != "0");
        ck2->add(pwr_, 0, 0, text_w("Read power setting") + S(26), edit_h(), W_);
        ck2->add(meters_, 0, 1, text_w("Read meters: TX/RX, output power, SWR, S-meter (Icom CI-V)") + S(26), edit_h(), W_);
        logmeas_ = check("Log measured peak output instead of the radio's Set power (default: Set power)",
                         u::get(s_, "cat_pwr_source", "set") == "measured");
        f->add(logmeas_, 8, 1, text_w("Log measured peak output instead of the radio's Set power (default: Set power)") + S(26),
               edit_h(), W_, 2);
        note_ = label("", f_small);
        color(note_, RGB(0x1a, 0x5a, 0x8a));
        f->add(note_, 9, 0, S(600), line_h(f_small) * 2 + S(4), EW, 3, 1, {0, S(4), 0, 0});
        Grid* tb = f->add_grid(10, 0, EW, 3, 1, {0, S(8), 0, 0});
        tb->col_weight(1, 1);
        HWND tst = button("Test connection", [this]() { test_cat(); });
        tb->add(tst, 0, 0, button_w("Test connection"), button_h(), W_);
        test_result_ = label("", f_mono_small, SS_CENTERIMAGE | SS_ENDELLIPSIS);
        tb->add(test_result_, 0, 1, S(400), button_h(), EW, 1, 1, {S(8), 0, 0, 0});
        // network
        HWND nb = group(" flrig / rigctld ");
        Grid* n = net_grid_ = p->add_group(nb, 2, 0, EW, 3, 1, {0, S(6), 0, S(6)});
        add_label(this, n, 0, 0, "Host");
        HWND host = edit(u::get(s_, "rig_host"));
        v_["rig_host"] = host;
        n->add(host, 0, 1, edit_w(24), edit_h(), W_, 1, 1, {0, S(3), 0, S(3)});
        add_label(this, n, 1, 0, "Port");
        HWND port = edit(u::get(s_, "rig_port"));
        v_["rig_port"] = port;
        n->add(port, 1, 1, edit_w(8), edit_h(), W_, 1, 1, {0, S(3), 0, S(3)});
        hint(this, n, 1, 2, "flrig 12345, rigctld 4532 (blank = default)");
        n->col_weight(3, 1);
        // poll rate
        Grid* ur = p->add_grid(4, 0, W_, 3, 1, {0, S(4), 0, 0});
        ur->hgap = S(6);
        HWND ul = label("Update from radio every", nullptr, SS_CENTERIMAGE);
        ur->add(ul, 0, 0, text_w("Update from radio every"), edit_h(), W_);
        int ms = (int)u::to_int(u::get(s_, "cat_poll_ms", "1000")).value_or(1000);
        Str best = "1 sec";
        int bd = 1 << 30;
        StrVec rnames;
        for (auto& [k, v] : RATES()) { rnames.push_back(k); if (std::abs(v - ms) < bd) { bd = std::abs(v - ms); best = k; } }
        rate_ = combo(rnames, false, best);
        ur->add(rate_, 0, 1, edit_w(9) + S(18), edit_h(), W_);
        hint(this, ur, 0, 2, "(frequency, mode and power; faster = snappier, slower = less USB traffic)");
        HWND nt = label("While connected, frequency, band and mode follow the radio. Press Enter in the frequency box, or "
                        "'Tune rig', to send a frequency/mode to the radio.", f_small);
        color(nt, GREY);
        p->add(nt, 5, 0, S(560), line_h(f_small) * 2 + S(4), EW, 3, 1, {0, S(6), 0, 0});
        p->row_weight(6, 1);
        refresh_ports();
        model_changed(false);
    }
    Str iface_kind() {
        Str l = combo_text(iface_);
        for (auto& [k, v] : IFACES()) if (k == l) return v;
        return "none";
    }
    void iface_changed() {
        Str k = iface_kind();
        if (cat_grid_) cat_grid_->enable(k == "cat");
        if (net_grid_) net_grid_->enable(k == "flrig" || k == "rigctld");
    }
    void refresh_ports() {
        auto ports = list_ports();
        StrVec vals;
        port_desc_.clear();
        for (auto& [d, desc] : ports) {
            port_desc_[d] = desc;
            vals.push_back(d + "  (" + u::replace_all(desc, " (" + d + ")", "") + ")");
        }
        Str cur = text(port_cb_);
        set_combo_values(port_cb_, vals);
        struct ClearSel { HWND h; ~ClearSel() { SendMessageW(h, CB_SETEDITSEL, 0, MAKELPARAM(-1, 0)); } } clear_sel{port_cb_};
        if (cur.empty() && !ports.empty()) {
            Str pick = ports[0].first;
            for (auto& [d, desc] : ports) {
                Str l = u::lower(desc);
                bool hit = false;
                for (auto kw : {"silicon labs", "cp210", "usb serial", "ftdi", "ch340", "icom", "yaesu", "kenwood"})
                    if (u::contains(l, kw)) hit = true;
                if (hit) { pick = d; break; }
            }
            cur = pick;
        }
        if (!cur.empty() && !u::contains(cur, "(")) {
            Str d = u::split(cur, ' ')[0];
            if (port_desc_.count(d)) cur = d + "  (" + u::replace_all(port_desc_[d], " (" + d + ")", "") + ")";
        }
        set_text(port_cb_, cur);
    }
    void model_changed(bool force) {
        const RadioDef* info = radio_by_name(combo_text(v_["cat_model"]));
        if (!info) return;
        if (force || text(v_["cat_baud"]).empty()) set_text(v_["cat_baud"], std::to_string(info->baud));
        SendMessageW(v_["cat_baud"], CB_SETEDITSEL, 0, MAKELPARAM(-1, 0));
        if (force || combo_text(v_["cat_stopbits"]).empty()) set_combo(v_["cat_stopbits"], std::to_string(info->stopbits));
        if (info->protocol == "icom") {
            if (force || text(v_["cat_civ"]).empty()) set_text(v_["cat_civ"], info->civ);
        } else if (force) set_text(v_["cat_civ"], "");
        set_text(maxp_hint_, "blank = " + std::to_string(info->max_power) + " W for this radio (used to convert power readings to watts)");
        Str pn = info->protocol == "icom" ? "Icom CI-V" : info->protocol == "kenwood" ? "Kenwood-style CAT"
               : info->protocol == "yaesu" ? "Yaesu CAT" : "Yaesu 5-byte binary CAT";
        set_text(note_, "Protocol: " + pn + "." + (info->note.empty() ? "" : "  Tip: " + info->note));
    }
    Settings cat_settings() {
        Settings d;
        for (auto& [k, h] : v_) if (u::starts(k, "cat_")) d[k] = u::trim(combo_text(h));
        d["cat_port"] = u::trim(text(port_cb_));
        d["cat_baud"] = u::trim(text(v_["cat_baud"]));
        d["cat_dtr"] = checked(dtr_) ? "1" : "0";
        d["cat_rts"] = checked(rts_) ? "1" : "0";
        d["cat_read_pwr"] = checked(pwr_) ? "1" : "0";
        d["cat_meters"] = checked(meters_) ? "1" : "0";
        d["cat_pwr_source"] = checked(logmeas_) ? "measured" : "set";
        Str rl = combo_text(rate_);
        for (auto& [k, v] : RATES()) if (k == rl) d["cat_poll_ms"] = std::to_string(v);
        return d;
    }
    void with_port(std::function<Str()> work) {
        app_->stop_rig();
        HWND me = hwnd;
        App* app = app_;
        run_bg<Str>(work,
                    [this, me, app](Str r) {
                        if (IsWindow(me) && Window::from(me) == this) set_text(test_result_, r);
                        app->start_rig();
                    },
                    [this, me, app](const Str& e) {
                        if (IsWindow(me) && Window::from(me) == this) set_text(test_result_, "Failed: " + e);
                        app->start_rig();
                    });
    }
    void test_cat() {
        Settings s = cat_settings();
        set_text(test_result_, "Testing...");
        with_port([s]() {
            auto rig = make_cat_rig(s);
            RigReading r;
            try { r = rig->read(); } catch (...) { rig->close(); throw; }
            rig->close();
            Str txt = "OK: " + freq_text(r.mhz) + " " + freq_unit() + "  " + r.mode;
            if (r.power) txt += "  set " + std::to_string(*r.power) + " W";
            auto& m = r.meters;
            if (m.has_tx) txt += m.tx ? "  TX" : "  RX";
            if (m.po_w) txt += "  Po " + num_text(*m.po_w, 1) + " W";
            if (m.swr) txt += "  SWR " + num_text(*m.swr, 1);
            if (!m.s_text.empty()) txt += "  " + m.s_text;
            if (!r.power && u::get(s, "cat_read_pwr") == "1") txt += "  (no power reply)";
            return txt;
        });
    }
    void detect_civ() {
        Settings s = cat_settings();
        const RadioDef* info = radio_by_name(u::get(s, "cat_model"));
        if (info && info->protocol != "icom") { set_text(test_result_, "Detect is only for Icom/Xiegu CI-V radios"); return; }
        set_text(test_result_, "Searching for radio...");
        std::vector<int> cands;
        for (auto& r : RADIOS)
            if (r.protocol == "icom") {
                int a = (int)strtol(r.civ.c_str(), nullptr, 16);
                if (std::find(cands.begin(), cands.end(), a) == cands.end()) cands.push_back(a);
            }
        HWND civ = v_["cat_civ"];
        HWND me = hwnd;
        app_->stop_rig();
        App* app = app_;
        run_bg<int>(
            [s, cands]() {
                auto rig = make_cat_rig(s);
                auto* ic = dynamic_cast<IcomRig*>(rig.get());
                int a = ic ? ic->detect_address(cands) : -1;
                rig->close();
                return a;
            },
            [this, me, civ, app](int a) {
                if (IsWindow(me) && Window::from(me) == this) {
                    if (a < 0) set_text(test_result_, "No CI-V radio answered (check port/baud)");
                    else {
                        set_text(civ, u::fmt("%02X", a));
                        set_text(test_result_, u::fmt("Found radio at CI-V address %02Xh", a));
                    }
                }
                app->start_rig();
            },
            [this, me, app](const Str& e) {
                if (IsWindow(me) && Window::from(me) == this) set_text(test_result_, "Failed: " + e);
                app->start_rig();
            });
    }
    // ---------------------------------------------------------------- backup page
    void build_backup(Grid* p) {
        p->col_weight(1, 1);
        add_label(this, p, 0, 0, "Backup folder");
        HWND d = edit(u::get(s_, "backup_dir"));
        v_["backup_dir"] = d;
        p->add(d, 0, 1, edit_w(50), edit_h(), EW, 1, 1, {0, S(4), 0, S(4)});
        HWND br = button("Browse...", [this]() {
            Str init = text(v_["backup_dir"]);
            if (init.empty()) init = u::env("USERPROFILE");
            Str f = pick_folder(this, "Choose backup folder", init);
            if (!f.empty()) set_text(v_["backup_dir"], f);
        });
        p->add(br, 0, 2, button_w("Browse..."), button_h(), W_, 1, 1, {S(6), 0, 0, 0});
        HWND tip = label("Tip: use a different drive, USB stick or cloud-synced folder (OneDrive, Dropbox...).", f_small);
        color(tip, GREY);
        p->add(tip, 1, 1, S(480), line_h(f_small) + S(4), W_, 2);
        bk_start_ = check("Back up when OpenLogBook starts", u::get(s_, "backup_startup") == "1");
        p->add(bk_start_, 2, 1, text_w("Back up when OpenLogBook starts") + S(26), edit_h(), W_, 2, 1, {0, S(10), 0, S(2)});
        bk_stop_ = check("Back up when OpenLogBook closes", u::get(s_, "backup_shutdown") == "1");
        p->add(bk_stop_, 3, 1, text_w("Back up when OpenLogBook closes") + S(26), edit_h(), W_, 2, 1, {0, S(2), 0, S(2)});
        bk_adif_ = check("Also save an ADIF copy of the whole log with each backup", u::get(s_, "backup_adif", "1") == "1");
        p->add(bk_adif_, 4, 1, text_w("Also save an ADIF copy of the whole log with each backup") + S(26), edit_h(), W_, 2, 1, {0, S(2), 0, S(2)});
        add_label(this, p, 5, 0, "Keep the newest");
        Grid* kf = p->add_grid(5, 1, W_, 2, 1, {0, S(6), 0, S(6)});
        HWND keep = edit(u::get(s_, "backup_keep", "20"), ES_NUMBER);
        v_["backup_keep"] = keep;
        kf->add(keep, 0, 0, edit_w(6), edit_h(), W_);
        HWND ud = CreateWindowExW(0, UPDOWN_CLASSW, L"", WS_CHILD | WS_VISIBLE | UDS_SETBUDDYINT | UDS_ARROWKEYS | UDS_NOTHOUSANDS,
                                  0, 0, 0, 0, hwnd, nullptr, hinst, nullptr);
        SendMessageW(ud, UDM_SETBUDDY, (WPARAM)keep, 0);
        ui::night_control(ud);
        kf->add(ud, 0, 1, S(18), edit_h(), W_);
        SendMessageW(ud, UDM_SETRANGE32, 1, 500);
        SendMessageW(ud, UDM_SETPOS32, 0, (LPARAM)u::to_int(u::get(s_, "backup_keep", "20")).value_or(20));
        HWND kl = label("backups (older ones are deleted automatically)", nullptr, SS_CENTERIMAGE);
        kf->add(kl, 0, 2, text_w("backups (older ones are deleted automatically)") + S(4), edit_h(), W_, 1, 1, {S(8), 0, 0, 0});
        add_label(this, p, 6, 0, "Last backup");
        Str lb = fmt_stamp(u::get(s_, "last_backup"));
        bk_last_ = label(lb.empty() ? "never" : lb, nullptr, SS_CENTERIMAGE);
        p->add(bk_last_, 6, 1, S(400), edit_h(), W_, 2, 1, {0, S(6), 0, S(6)});
        Grid* bf = p->add_grid(7, 1, W_, 2, 1, {0, S(10), 0, 0});
        bf->hgap = S(6);
        int c = 0;
        for (auto& [t, fn] : std::vector<std::pair<Str, std::function<void()>>>{
                 {"Back up now", [this]() { backup_now(); }},
                 {"Open backup folder", [this]() {
                      Str d = u::trim(text(v_["backup_dir"]));
                      if (!d.empty() && u::dir_exists(d)) u::open_shell(d);
                  }},
                 {"Restore from backup...", [this]() { app_->restore_backup(); }}}) {
            HWND b = button(t, fn);
            bf->add(b, 0, c++, button_w(t), button_h(), W_);
        }
        p->row_weight(8, 1);
    }
    Settings backup_settings() {
        Str keep = u::trim(text(v_["backup_keep"]));
        Str k = u::is_digits(keep) && !keep.empty() ? std::to_string(std::max<long long>(1, u::to_int(keep).value_or(20))) : "20";
        return {{"backup_dir", u::trim(text(v_["backup_dir"]))},
                {"backup_startup", checked(bk_start_) ? "1" : "0"},
                {"backup_shutdown", checked(bk_stop_) ? "1" : "0"},
                {"backup_adif", checked(bk_adif_) ? "1" : "0"},
                {"backup_keep", k}};
    }
    void backup_now() {
        Settings b = backup_settings();
        for (auto& [k, v] : b) app_->settings[k] = v;
        app_->log->set_settings(b);
        if (app_->auto_backup("manual", true)) set_text(bk_last_, fmt_stamp(u::get(app_->settings, "last_backup")));
    }
    // ---------------------------------------------------------------- tab order page
    void build_tab_order(Grid* p) {
        auto [o, s] = app_->tab_order();
        tab_order_ = o;
        tab_skip_ = s;
        p->col_weight(0, 1);
        p->row_weight(1, 1);
        HWND intro = label("Tab moves through the New Contact boxes from top to bottom (Shift+Tab goes back). Select a box and "
                           "move it, or mark it Skip so Tab passes over it (you can still click it). Keys: Alt+Up / Alt+Down "
                           "move, Space toggles Skip. A saved New Contact layout goes left to right, row by row, and uses only the Skip marks. "
                           "Fields that are not on the default form are listed too, for the layouts that have them.");
        p->add(intro, 0, 0, S(600), line_h() * 5 + S(4), EW, 2, 1, {0, 0, 0, S(6)});
        lb_ = make(L"LISTBOX", "", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS,
                   WS_EX_CLIENTEDGE, f_mono_big);
        p->add(lb_, 1, 0, S(300), S(260), NSEW);
        on_command(lb_, [this](int code) { if (code == LBN_DBLCLK) tab_toggle(); });
        Grid* bf = p->add_grid(1, 1, N_, 1, 1, {S(10), 0, 0, 0});
        bf->vgap = S(4);
        int r = 0, bw = S(140);
        auto btn = [&](const Str& t, std::function<void()> fn, int top = 0) {
            HWND b = button(t, fn);
            bf->add(b, r++, 0, bw, button_h(), EW, 1, 1, {0, top, 0, 0});
        };
        btn("Move to top", [this]() { tab_move(-1000); });
        btn("Move up", [this]() { tab_move(-1); });
        btn("Move down", [this]() { tab_move(1); });
        btn("Move to bottom", [this]() { tab_move(1000); });
        btn("Skip / Include", [this]() { tab_toggle(); }, S(10));
        btn("Reset to default", [this]() { tab_order_ = app_->tab_fields(); tab_skip_.clear(); tab_fill(0); }, S(10));
        Str t = "Also set Time On to the current time when Tab reaches it";
        tabset_ = check(t, u::get(s_, "tab_sets_time", "0") == "1");
        p->add(tabset_, 2, 0, text_w(t) + S(26), edit_h(), W_, 2, 1, {0, S(6), 0, 0});
        tab_fill(0);
    }
    void tab_fill(int sel) {
        SendMessageW(lb_, WM_SETREDRAW, FALSE, 0);
        int top = (int)SendMessageW(lb_, LB_GETTOPINDEX, 0, 0);
        SendMessageW(lb_, LB_RESETCONTENT, 0, 0);
        int n = 0;
        for (auto& k : tab_order_) {
            const Str title = form_box_title(k);
            Str line = tab_skip_.count(k) ? "  --  " + title + "   (skipped)" : u::fmt("%3d.  ", ++n) + title;
            SendMessageW(lb_, LB_ADDSTRING, 0, (LPARAM)u::W(line).c_str());
        }
        SendMessageW(lb_, LB_SETTOPINDEX, top, 0);
        SendMessageW(lb_, LB_SETCURSEL, sel, 0);
        SendMessageW(lb_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(lb_, nullptr, TRUE);
    }
    void tab_move(int how) {
        int i = (int)SendMessageW(lb_, LB_GETCURSEL, 0, 0);
        if (i < 0) return;
        Str k = tab_order_[i];
        tab_order_.erase(tab_order_.begin() + i);
        int j = std::max(0, std::min((int)tab_order_.size(), i + how));
        tab_order_.insert(tab_order_.begin() + j, k);
        tab_fill(j);
    }
    void tab_toggle() {
        int i = (int)SendMessageW(lb_, LB_GETCURSEL, 0, 0);
        if (i < 0) return;
        Str k = tab_order_[i];
        if (tab_skip_.count(k)) tab_skip_.erase(k); else tab_skip_.insert(k);
        if (tab_skip_.size() == tab_order_.size()) tab_skip_.erase(k);   // keep at least one box in the tab sequence
        tab_fill(i);
    }
    // ---------------------------------------------------------------- carry forward page
    void build_carry(Grid* p) {
        p->col_weight(0, 1);
        HWND intro = label("Ticked fields keep the last contact's value after you log a QSO or press Clear; everything else is "
                           "cleared. They are also filled from the last contact in the log when OpenLogBook starts. The date and time, "
                           "what callsign lookups fill in, and the other station's park and summit are never carried, so they are "
                           "not in this list. With a radio connected, Freq, Band and Mode always follow the radio.");
        p->add(intro, 0, 0, S(600), line_h() * 4 + S(4), EW, 1, 1, {0, 0, 0, S(6)});
        Grid* g = p->add_grid(1, 0, N_ | W_);
        auto cur = app_->carry_fields();
        StrVec keys;
        for (auto& k : app_->default_tab_order) if (App::may_carry(k)) keys.push_back(k);
        for (auto& k : app_->form_extras_shown()) if (App::may_carry(k)) keys.push_back(k);   // boxes a saved New Contact layout adds
        for (auto& k : cur) if (std::find(keys.begin(), keys.end(), k) == keys.end()) carry_other_.push_back(k);
        int per = ((int)keys.size() + 2) / 3;
        for (size_t i = 0; i < keys.size(); i++) {
            const Str t = form_box_title(keys[i]);
            HWND c = check(t, cur.count(keys[i]) > 0);
            g->add(c, (int)i % per, (int)i / per, text_w(t) + S(26), line_h() + S(4), W_, 1, 1, {0, S(1), S(26), S(1)});
            carry_.push_back({keys[i], c});
        }
        Grid* b = p->add_grid(2, 0, W_, 1, 1, {0, S(10), 0, 0});
        b->hgap = S(6);
        int c = 0;
        auto btn = [&](const Str& t, std::function<void()> fn) {
            HWND x = button(t, fn);
            b->add(x, 0, c++, button_w(t), button_h(), W_);
        };
        btn("All", [this]() { for (auto& [k, h] : carry_) set_check(h, true); });
        btn("None", [this]() { for (auto& [k, h] : carry_) set_check(h, false); });
        btn("Default", [this]() {
            for (auto& [k, h] : carry_) set_check(h, std::find(App::DEFAULT_CARRY.begin(), App::DEFAULT_CARRY.end(), k) != App::DEFAULT_CARRY.end());
        });
        p->row_weight(3, 1);
    }
    void build_wsjtx(Grid* p) {
        p->col_weight(1, 1);
        HWND t = label("External Logging", f_bold);
        p->add(t, 0, 0, text_w("External Logging", f_bold), line_h(f_bold) + S(4), W_, 3);
        wsjtx_on_ = check("Log the contacts made in an external program, such as WSJT-X or JTDX (looked up and saved here)",
                          u::get(s_, "wsjtx_enabled") == "1");
        p->add(wsjtx_on_, 1, 0, text_w("Log the contacts made in an external program, such as WSJT-X or JTDX (looked up and saved here)") + S(26),
               edit_h(), W_, 3);
        wsjtx_fill_ = check("Put the station you pick in the external program in the Callsign box", u::get(s_, "wsjtx_fill", "1") == "1");
        p->add(wsjtx_fill_, 2, 0, text_w("Put the station you pick in the external program in the Callsign box") + S(26), edit_h(), W_, 3);
        Str st = "Check POTA, SOTA, WWFF and Tiles spots for the station: fill in its references and add the spot to Notes";
        wsjtx_spots_ = check(st, u::get(s_, "wsjtx_spots") == "1");
        p->add(wsjtx_spots_, 3, 0, text_w(st) + S(26), edit_h(), W_, 3);
        row(p, 4, "UDP address", "wsjtx_addr", false, 16, "127.0.0.1, or a multicast group such as 224.0.0.1");
        row(p, 5, "UDP port", "wsjtx_port", false, 8, "2237 unless you changed it");
        HWND n = label("In WSJT-X or JTDX: File > Settings > Reporting > UDP Server, the same address and port, with \"Accept UDP requests\" "
                       "not needed. To share WSJT-X with JTAlert or GridTracker as well, use a multicast address (224.0.0.1) in all "
                       "of them. While External Logging is on, OpenLogBook leaves the radio to the other program: it does not connect to "
                       "the radio or report it as lost. Your Rig control settings are kept and used again when this is turned off.", f_small);
        color(n, GREY);
        p->add(n, 6, 0, S(560), line_h(f_small) * 5, EW, 3, 1, {0, S(10), 0, 0});
        p->row_weight(7, 1);
    }
    void build_dups(Grid* p) {
        p->col_weight(2, 1);
        HWND dh = label("Dups", f_bold);
        p->add(dh, 0, 0, text_w("Dups", f_bold), line_h(f_bold) + S(4), W_, 3, 1, {0, 0, 0, S(6)});
        add_label(this, p, 1, 0, "Within the last");
        Grid* dg = p->add_grid(1, 1, W_, 2, 1, {0, S(4), 0, S(4)});
        dg->hgap = S(8);
        HWND hrs = edit(u::get(s_, "dup_hours", "24"));
        v_["dup_hours"] = hrs;
        dg->add(hrs, 0, 0, edit_w(6), edit_h(), W_);
        dg->add(label("hours (0 = off)", nullptr, SS_CENTERIMAGE), 0, 1, text_w("hours (0 = off)") + S(4), edit_h(), W_);
        dup_band_ = check("Same band", u::get(s_, "dup_band", "1") == "1");
        dg->add(dup_band_, 0, 2, text_w("Same band") + S(26), edit_h(), W_, 1, 1, {S(12), 0, 0, 0});
        dup_mode_ = check("Same mode", u::get(s_, "dup_mode", "1") == "1");
        dg->add(dup_mode_, 0, 3, text_w("Same mode") + S(26), edit_h(), W_);
        hint(this, p, 2, 1, "Previous QSOs shows such contacts in red", 2);
        HWND n = label("When you type a callsign, Previous QSOs with this station shows in red each contact made within these hours "
                       "(and, if ticked, on the band and mode in the New Contact boxes). The red follows Band and Mode as you change them.",
                       f_small);
        color(n, GREY);
        p->add(n, 3, 0, S(560), line_h(f_small) * 3, EW, 3, 1, {0, S(10), 0, 0});
        p->row_weight(4, 1);
    }
    void build_downloads(Grid* p) {
        p->col_weight(1, 1);
        HWND t = label("Download addresses", f_bold);
        p->add(t, 0, 0, text_w("Download addresses", f_bold), line_h(f_bold) + S(4), W_, 3);
        HWND in = label("Where OpenLogBook gets its free data. Change one only if its source moves; Default puts back the address "
                        "OpenLogBook came with.", f_small);
        color(in, GREY);
        p->add(in, 1, 0, S(560), line_h(f_small) * 2 + S(4), EW, 3);
        int r = 2;
        for (auto& d : download_sources()) {
            add_label(this, p, r, 0, d.title);
            Str cur = u::trim(u::get(s_, "url_" + d.key));
            HWND e = edit(cur.empty() ? d.def : cur);
            url_[d.key] = e;
            p->add(e, r, 1, edit_w(40), edit_h(), EW, 1, 1, {0, S(4), 0, 0});
            Str def = d.def;
            HWND b = button("Default", [e, def]() { set_text(e, def); });
            p->add(b, r, 2, button_w("Default"), button_h(), W_, 1, 1, {0, S(4), 0, 0});
            HWND a = label(d.about, f_small);
            color(a, GREY);
            p->add(a, r + 1, 1, S(400), line_h(f_small) + S(2), EW, 2);
            r += 2;
        }
        url_check_ = button("Check addresses", [this]() { check_urls(); });
        p->add(url_check_, r, 1, button_w("Check addresses"), button_h(), W_, 1, 1, {0, S(10), 0, 0});
        url_result_ = label("", nullptr);
        p->add(url_result_, r + 1, 0, S(560), line_h() * 6, EW, 3, 1, {0, S(6), 0, 0});
        p->row_weight(r + 2, 1);
    }
    // Asks each server whether the file is there (no download).
    void check_urls() {
        std::vector<std::pair<Str, Str>> list;
        for (auto& d : download_sources()) list.push_back({d.title, u::trim(text(url_[d.key]))});
        enable(url_check_, false);
        set_text(url_result_, "Checking...");
        HWND me = hwnd;
        run_bg<Str>(
            [list]() {
                Str out;
                for (auto& [title, url] : list) {
                    HttpResult h = http_request("HEAD", url, "", {}, 20000);
                    if (!h.ok() && h.status != 0) h = http_request("GET", url, "", {"Range: bytes=0-0"}, 20000);   // some servers refuse HEAD
                    Str res = h.ok() || h.status == 206 ? "OK" : h.status ? "NOT FOUND (HTTP " + std::to_string(h.status) + ")"
                                                                          : "no answer: " + h.error;
                    out += title + ":  " + res + "\n";
                }
                return out;
            },
            [this, me](Str out) {
                if (!IsWindow(me)) return;
                set_text(url_result_, out);
                enable(url_check_, true);
            });
    }
    void build_spotting(Grid* p) {
        p->col_weight(1, 1);
        HWND intro = label("Right-click a contact in the log and choose Spot this station to tell others it is on the air.", f_small);
        p->add(intro, 0, 0, S(560), line_h(f_small) + S(4), EW, 3, 1, {0, 0, 0, S(8)});
        row(p, 1, "Spot as (callsign)", "spot_call", false, 16, "blank = your station callsign");
        HWND t1 = label("POTA", f_bold);
        p->add(t1, 2, 0, text_w("POTA", f_bold), line_h(f_bold) + S(4), W_, 3, 1, {0, S(10), 0, 0});
        HWND pn = label("Needs no account: spots go to pota.app under the callsign above.", f_small);
        color(pn, GREY);
        p->add(pn, 3, 0, S(560), line_h(f_small) + S(4), EW, 3);
        HWND t2 = label("DX clusters", f_bold);
        p->add(t2, 4, 0, text_w("DX clusters", f_bold), line_h(f_bold) + S(4), W_, 3, 1, {0, S(10), 0, 0});
        HWND cn = label("Click the box in front of a cluster to turn it on or off; several can be on. The ones turned on feed the DX "
                        "spot list, and any of them can be chosen when you spot a station. They log you in with the callsign above.", f_small);
        color(cn, GREY);
        p->add(cn, 5, 0, S(560), line_h(f_small) * 2 + S(4), EW, 3);
        clusters_ = load_clusters(s_);
        clv_.attach(this, listview(LVS_SINGLESEL | LVS_NOSORTHEADER));
        clv_.columns({"On", "Cluster", "Status", "Address", "Port", "Skimmer", "Log in as", "Software", "Location / notes"},
                     {32, 84, 200, 150, 46, 66, 76, 80, 340});
        clv_.sortable = false;
        clv_.on_click = [this](int i) { if (on_box()) toggle_cluster(i); else show_clusters(-1); };
        clv_.on_dblclick = [this]() {
            auto v = clv_.selected();
            if (v.empty()) return;
            if (on_box()) toggle_cluster(v[0]);
            else edit_cluster(false);
        };
        clv_.on_key = [this](int vk) {
            auto v = clv_.selected();
            if (v.empty()) return;
            if (vk == VK_SPACE) toggle_cluster(v[0]);
            if (vk == VK_DELETE) delete_cluster();
        };
        p->add(clv_.hwnd, 6, 0, S(600), S(165), NSEW, 3, 1, {0, S(4), 0, S(4)});
        clv_state_ = label("", f_small, SS_NOPREFIX | SS_ENDELLIPSIS);   // the highlighted cluster's status in full
        p->add(clv_state_, 7, 0, S(560), line_h(f_small) + S(2), EW, 3, 1, {0, 0, 0, S(4)});
        Grid* cb = p->add_grid(8, 0, EW, 3);
        cb->hgap = S(6);
        int c = 0;
        auto btn = [&](const Str& t, std::function<void()> fn) { cb->add(button(t, fn), 0, c++, button_w(t), button_h(), W_); };
        btn("Turn on / off", [this]() { auto v = clv_.selected(); if (v.empty()) info(this, "Highlight a cluster in the list first."); else toggle_cluster(v[0]); });
        btn("Add...", [this]() { edit_cluster(true); });
        btn("Edit...", [this]() { edit_cluster(false); });
        btn("Delete", [this]() { delete_cluster(); });
        btn("Put back starting list", [this]() { restore_clusters(); });
        cb->col_weight(c, 1);
        show_clusters(0);
        set_timer(1000, [this]() { show_clusters(-1); });
        HWND t3 = label("SOTA and WWFF", f_bold);
        p->add(t3, 9, 0, text_w("SOTA and WWFF", f_bold), line_h(f_bold) + S(4), W_, 3, 1, {0, S(10), 0, 0});
        HWND sn = label("Not sent directly. The SOTA site's rules require approval for programs that post to it, and WWFF "
                        "spotting needs a key from its administrator. Spot these contacts on the DX cluster instead.", f_small);
        color(sn, GREY);
        p->add(sn, 10, 0, S(560), line_h(f_small) * 3 + S(4), EW, 3);
        p->row_weight(6, 1);
    }
    std::vector<ClusterNode> clusters_;   // as edited; saved with the other settings
    ListView clv_;
    HWND clv_state_ = nullptr;
    std::vector<StrVec> clv_rows_;
    // Was the click on the check box column?
    bool on_box() {
        LVHITTESTINFO h{};
        h.pt = clv_.click_pt;
        return ListView_SubItemHitTest(clv_.hwnd, &h) >= 0 && h.iSubItem == 0;
    }
    // sel: row to highlight, -1 = only refresh what changed
    void show_clusters(int sel) {
        auto st = clusters_state();
        bool running = clusters_running();
        std::vector<ClusterNode> saved = load_clusters(app_->settings);
        std::vector<StrVec> rows;
        for (auto& n : clusters_) {
            bool was_on = false;
            for (auto& o : saved) if (o.name == n.name) was_on = o.on;
            Str state = n.on == was_on ? Str() : n.on ? "Connects when you press Save" : "Off when you press Save";
            if (state.empty() && n.on) state = st.count(n.name) ? st[n.name] : running ? "Connecting..." : "Waiting: DX spots are not shown";
            rows.push_back({n.on ? "\xE2\x98\x91" : "\xE2\x98\x90", n.name, state, n.host, std::to_string(n.port), n.skimmer ? "Shown" : "Hidden",
                            cluster_login(n, s_), n.software, n.notes});
        }
        auto cur = clv_.selected();
        int at = sel >= 0 ? sel : cur.empty() ? -1 : cur[0];
        if (at >= (int)rows.size()) at = (int)rows.size() - 1;
        set_text(clv_state_, at < 0 ? Str() : rows[at][1] + ": " + (rows[at][2].empty() ? Str("off") : rows[at][2]));
        if (sel < 0 && rows == clv_rows_) return;
        clv_rows_ = rows;
        clv_.set_rows(rows);
        if (at >= 0) clv_.select({at}, sel >= 0);
    }
    void toggle_cluster(int i) {
        if (i < 0 || i >= (int)clusters_.size()) return;
        clusters_[i].on = !clusters_[i].on;
        show_clusters(i);
    }
    void edit_cluster(bool adding) {
        auto v = clv_.selected();
        if (!adding && v.empty()) { info(this, "Highlight a cluster in the list first."); return; }
        int i = adding ? (int)clusters_.size() : v[0];
        StrVec taken;
        for (int k = 0; k < (int)clusters_.size(); k++) if (k != i) taken.push_back(clusters_[k].name);
        Settings st = s_;
        st["spot_call"] = u::trim(text(v_["spot_call"]));
        ClusterDialog d(this, adding ? ClusterNode() : clusters_[i], taken, st, adding);
        if (d.run_modal() != 1) return;
        if (adding) clusters_.push_back(d.node);
        else clusters_[i] = d.node;
        show_clusters(i);
    }
    void delete_cluster() {
        auto v = clv_.selected();
        if (v.empty()) { info(this, "Highlight a cluster in the list first."); return; }
        if (!ask(this, "Delete " + clusters_[v[0]].name + " from the list?")) return;
        clusters_.erase(clusters_.begin() + v[0]);
        show_clusters(v[0]);
    }
    void restore_clusters() {   // only the ones that are missing: nothing of the user's is changed
        int n = 0;
        for (auto& x : starter_clusters()) {
            bool have = false;
            for (auto& y : clusters_) if (u::lower(y.name) == u::lower(x.name) || (y.host == x.host && y.port == x.port)) have = true;
            if (!have) { clusters_.push_back(x); n++; }
        }
        show_clusters(-1);
        info(this, n ? "Added " + std::to_string(n) + (n == 1 ? " cluster." : " clusters.") : Str("The list already has every cluster of the starting list."));
    }
    void cancel() {
        close();
    }
    void save() {
        Settings nw = s_;
        for (auto& [k, h] : v_) nw[k] = u::trim(combo_text(h));
        nw["rig_type"] = iface_kind();
        for (auto& [k, v] : cat_settings()) nw[k] = v;
        for (auto& [k, v] : backup_settings()) nw[k] = v;
        nw.erase("last_backup");
        nw["spot_call"] = u::upper(nw["spot_call"]);
        nw["op_initials"] = u::upper(u::trim(nw["op_initials"]));
        if (!nw["station_latlon"].empty()) {
            auto ll = parse_latlon(nw["station_latlon"]);
            if (!ll) {
                pages_.select(0);
                warn(this, "Latitude, longitude: enter two numbers, for example 41.714981, -72.727245\n(south and west are negative).");
                return;
            }
            nw["station_latlon"] = u::fmt("%.6f, %.6f", ll->lat, ll->lon);
        }
        for (char ch : nw["op_initials"])
            if (!isalnum((unsigned char)ch) || nw["op_initials"].size() > 6) {
                warn(this, "Operator initials: up to 6 letters or digits, for example DMP.");
                return;
            }
        nw["dx_clusters"] = dump_clusters(clusters_);
        nw["dup_band"] = checked(dup_band_) ? "1" : "0";
        nw["dup_mode"] = checked(dup_mode_) ? "1" : "0";
        {
            auto h = u::to_double(nw["dup_hours"]);
            if (nw["dup_hours"].empty()) nw["dup_hours"] = "0";
            else if (!h || *h < 0 || *h > 8760) {
                pages_.select(9);
                warn(this, "Dups: enter the number of hours, 0 to 8760 (0 turns the red rows off).");
                return;
            }
        }
        for (auto& d : download_sources()) {
            Str v = u::trim(text(url_[d.key]));
            if (!v.empty() && !u::starts(u::lower(v), "http://") && !u::starts(u::lower(v), "https://")) {
                pages_.select(8);
                warn(this, d.title + ": the address must start with https:// or http://");
                return;
            }
            nw["url_" + d.key] = v == d.def ? "" : v;   // empty = the built-in address, which may be updated later
        }
        if (nw["rig_type"] == "cat" && !nw["cat_civ"].empty()) {
            static const std::regex hexre("^[0-9A-Fa-f]+$");
            if (!std::regex_match(nw["cat_civ"], hexre)) {
                warn(this, "CI-V address must be hex, e.g. 94 or B6.");
                return;
            }
            nw["cat_civ"] = u::upper(nw["cat_civ"]);
        }
        nw["station_callsign"] = u::upper(nw["station_callsign"]);
        nw["operator"] = u::upper(nw["operator"]);
        Str grid = nw["my_gridsquare"];
        if (!grid.empty() && !grid_to_latlon(grid)) {
            warn(this, "My grid square is not valid (use 4 or 6 characters, e.g. FN31pr).");
            return;
        }
        if (grid.size() >= 6) grid = u::upper(grid.substr(0, 2)) + grid.substr(2, 2) + u::lower(grid.substr(4));
        else grid = u::upper(grid);
        nw["my_gridsquare"] = grid;
        nw["auto_lookup"] = checked(auto_) ? "1" : "0";
        nw["qrz_upload_live"] = checked(live_) && !nw["qrz_logbook_key"].empty() ? "1" : "0";
        nw["wsjtx_enabled"] = checked(wsjtx_on_) ? "1" : "0";
        nw["wsjtx_fill"] = checked(wsjtx_fill_) ? "1" : "0";
        nw["wsjtx_spots"] = checked(wsjtx_spots_) ? "1" : "0";
        if (!u::to_int(nw["wsjtx_port"]) || *u::to_int(nw["wsjtx_port"]) < 1 || *u::to_int(nw["wsjtx_port"]) > 65535) nw["wsjtx_port"] = "2237";
        if (nw["wsjtx_addr"].empty()) nw["wsjtx_addr"] = "127.0.0.1";
        {   // an account entered just now: turn its lookup on
            auto ms = lookup_methods(app_->settings);
            for (auto& m : ms)
                for (Str acct : {"qrz", "hamqth"})
                    if (m.key == acct && u::get(app_->settings, acct + "_user").empty() && !nw[acct + "_user"].empty() &&
                        !nw[acct + "_password"].empty())
                        m.on = true;
            nw["lookup_methods"] = lookup_methods_text(ms);
        }
        nw["tab_order"] = json_list(tab_order_);
        nw["tab_skip"] = json_list(StrVec(tab_skip_.begin(), tab_skip_.end()));
        nw["tab_sets_time"] = checked(tabset_) ? "1" : "0";
        StrVec cf = carry_other_;   // boxes of layouts not in use now
        for (auto& [k, h] : carry_) if (checked(h)) cf.push_back(k);
        nw["carry_fields"] = json_list(cf);
        App* app = app_;
        close();
        app->apply_settings(nw);
        app->apply_tab_order();
    }
};
void open_settings_dialog(App* app, int tab) {
    SettingsDialog d(app, tab);
    d.run_modal();
}

// ====================================================================== calculator
class CalculatorDialog : public Window {
public:
    explicit CalculatorDialog(App* app) : app_(app) {
        create("Distance & bearing calculator", 460, 400, app, true, true);
        root.margin = S(12);
        root.col_weight(0, 1);
        root.row_weight(5, 1);
        HWND l1 = label("From (grid, callsign, or lat,lon)");
        root.add(l1, 0, 0, S(300), line_h(), W_);
        a_ = edit(u::get(app->settings, "my_gridsquare"));
        root.add(a_, 1, 0, edit_w(30), edit_h(), EW, 1, 1, {0, 0, 0, S(8)});
        HWND l2 = label("To (grid, callsign, or lat,lon)");
        root.add(l2, 2, 0, S(300), line_h(), W_);
        b_ = edit();
        root.add(b_, 3, 0, edit_w(30), edit_h(), EW, 1, 1, {0, 0, 0, S(8)});
        Grid* bf = root.add_grid(4, 0, W_);
        bf->hgap = S(6);
        HWND c = button("Calculate", [this]() { calc(); });
        bf->add(c, 0, 0, button_w("Calculate"), button_h(), W_);
        HWND m = button("Show on map", [this]() { map(); });
        bf->add(m, 0, 1, button_w("Show on map"), button_h(), W_);
        out_ = label("", f_mono);
        root.add(out_, 5, 0, S(420), line_h(f_mono) * 7, NSEW, 1, 1, {0, S(10), 0, 0});
        on_enter = [this]() { calc(); };
        fit_window(this);
        destroy_later();
        show();
        SetFocus(b_);
    }
private:
    App* app_;
    HWND a_, b_, out_;
    std::optional<std::pair<LatLon, LatLon>> res_;
    struct Pt { bool ok = false; LatLon ll; Str desc; };
    static Pt point(App* app, const Str& text) {
        Pt p;
        Str t = u::trim(text);
        if (t.empty()) return p;
        static const std::regex re(R"(^\s*(-?\d+(\.\d+)?)\s*[, ]\s*(-?\d+(\.\d+)?)\s*$)");
        std::smatch m;
        if (std::regex_match(t, m, re)) {
            p.ok = true; p.ll = {std::stod(m[1]), std::stod(m[3])}; p.desc = "lat/lon";
            return p;
        }
        if (auto ll = grid_to_latlon(t)) { p.ok = true; p.ll = *ll; p.desc = "grid"; return p; }
        StrVec errs;
        Row r = app->lookup_now(u::upper(t), errs);
        auto la = u::to_double(u::get(r, "lat")), lo = u::to_double(u::get(r, "lon"));
        if (la && lo) {
            p.ok = true; p.ll = {*la, *lo};
            p.desc = u::upper(t) + " (" + u::get(r, "loc_quality") + ", " + u::get(r, "country") + ")";
        }
        return p;
    }
    void calc() {
        Str a = text(a_), b = text(b_);
        set_text(out_, "Calculating...");
        App* app = app_;
        HWND me = hwnd;
        using R = std::pair<Pt, Pt>;
        run_bg<R>([app, a, b]() { return R{point(app, a), point(app, b)}; },
                  [this, me, app](R r) {
                      if (!IsWindow(me) || Window::from(me) != this) return;
                      if (!r.first.ok || !r.second.ok) { set_text(out_, "Could not resolve one of the locations."); return; }
                      auto pa = r.first.ll, pb = r.second.ll;
                      PathInfo p = path_info(pa.lat, pa.lon, pb.lat, pb.lon);
                      Str un = u::get(app->settings, "units", "mi");
                      res_ = std::make_pair(pa, pb);
                      Str t = u::fmt("From: %.4f, %.4f  [", pa.lat, pa.lon) + r.first.desc + "]\r\n" +
                              u::fmt("To:   %.4f, %.4f  [", pb.lat, pb.lon) + r.second.desc + "]\r\n\r\n" +
                              "Short path: " + fmt_dist(p.dist_km, un) + "  (" + u::commas(std::llround(p.dist_km)) + " km)\r\n" +
                              u::fmt("  Bearing:  %.1f\xC2\xB0  ", p.sp_bearing) + compass(p.sp_bearing) + "\r\n" +
                              "Long path:  " + fmt_dist(p.lp_km, un) + "\r\n" +
                              u::fmt("  Bearing:  %.1f\xC2\xB0  ", p.lp_bearing) + compass(p.lp_bearing);
                      set_text(out_, t);
                  });
    }
    void map() {
        if (!res_) return;
        MapPoint pt;
        pt.call = u::upper(text(b_));
        pt.lat = res_->second.lat;
        pt.lon = res_->second.lon;
        MapWindow* mw = app_->get_map();
        mw->set_data({pt}, res_->first, u::upper(text(a_)), 0, mw->units, "Calculator", true);
    }
};
void open_calculator(App* app) { new CalculatorDialog(app); }

// ====================================================================== ADIF import field mapping
class FieldMapDialog : public Window {
public:
    FieldMapDialog(App* app, const Str& fname, int nrec, const std::vector<UnknownField>& unknown, const std::map<Str, Str>& saved)
        : unknown_(unknown) {
        create("Import ADIF - " + fname, 980, 620, app, true, true, 700, 420);
        targets_ = {{"(nothing)", MAP_IGNORE}, {"Notes  (adds 'Field: value')", MAP_NOTES}, {"Comment  (appends value)", MAP_COMMENT}};
        static const std::set<Str> skip_cols = {"id", "call", "qso_date", "time_on", "qrzcom_qso_upload_status",
                                                "qrzcom_qso_upload_date", "qrz_logid", "notes", "comment"};
        std::vector<std::pair<Str, Str>> fields;
        for (auto& f : QSO_FIELDS) if (!skip_cols.count(f.col)) fields.push_back({field_label(f.col, f.label), f.col});
        std::sort(fields.begin(), fields.end(), [](auto& a, auto& b) { return u::lower(a.first) < u::lower(b.first); });
        for (auto& [lab, col] : fields) targets_.push_back({lab + "  [" + col + "]", col});
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        Str msg = unknown.empty()
                      ? u::commas(nrec) + " QSOs found. Every field in this file is recognised - nothing to map."
                      : u::commas(nrec) + " QSOs found. Fields marked 'kept' (e.g. AC Log's Other - Other9, Event) are always saved "
                        "in their own field; you can also copy them into a OpenLogBook field such as My POTA park. Fields marked '-' are "
                        "only imported if you pick somewhere to put them. Choices are remembered. Park/summit refs are merged; other "
                        "fields only fill empty boxes. Select one or more rows, then choose where to copy them below.";
        HWND intro = label(msg);
        root.add(intro, 0, 0, S(940), line_h() * 3 + S(6), EW, 1, 1, {0, 0, 0, S(6)});
        lv_.attach(this, listview());
        lv_.sortable = false;
        lv_.columns({"Field in file", "QSOs", "Stored", "Most common values", "Also copy to"}, {150, 70, 60, 420, 240});
        root.add(lv_.hwnd, 1, 0, S(900), S(300), NSEW);
        for (auto& f : unknown) {
            Str choice = saved.count(f.field) ? saved.at(f.field) : f.suggestion;
            bool found = false;
            for (auto& t : targets_) if (t.second == choice) found = true;
            choice_[f.field] = found ? choice : Str(MAP_IGNORE);
        }
        Grid* pick = root.add_grid(2, 0, EW, 1, 1, {0, S(6), 0, 0});
        pick->hgap = S(6);
        HWND pl = label("Also copy selected field(s) to:", nullptr, SS_CENTERIMAGE);
        pick->add(pl, 0, 0, text_w("Also copy selected field(s) to:") + S(4), edit_h(), W_);
        StrVec names;
        for (auto& t : targets_) names.push_back(t.first);
        cb_ = combo(names, false, names[0], [this]() {
            Str v = target_of(combo_text(cb_));
            for (int i : lv_.selected()) choice_[unknown_[i].field] = v;
            refresh(false);
        });
        pick->add(cb_, 0, 1, edit_w(38) + S(18), edit_h(), W_);
        enable(cb_, !unknown.empty());
        Grid* bot = root.add_grid(3, 0, EW, 1, 1, {0, S(10), 0, 0});
        bot->hgap = S(6);
        skip_ = check("Skip QSOs already in the log (recommended)", true);
        bot->add(skip_, 0, 0, text_w("Skip QSOs already in the log (recommended)") + S(26), button_h(), W_);
        fill_ = check("...but fill their blank fields from this file", true);
        bot->add(fill_, 0, 1, text_w("...but fill their blank fields from this file") + S(26), button_h(), W_);
        bot->col_weight(2, 1);
        int c = 3;
        auto btn = [&](const Str& t, std::function<void()> fn, bool big = false) {
            HWND x = button(t, fn, big);
            bot->add(x, 0, c++, button_w(t) + (big ? S(16) : 0), button_h() + (big ? S(4) : 0), E_);
        };
        if (!unknown.empty()) {
            btn("Copy none", [this]() { for (auto& [k, v] : choice_) v = MAP_IGNORE; refresh(false); });
            btn("All to Notes", [this]() { for (auto& [k, v] : choice_) v = MAP_NOTES; refresh(false); });
        }
        btn("Cancel", [this]() { close(); });
        btn("Import", [this]() { ok(); }, true);
        fit_window(this);
        on_notify(lv_.hwnd, [this](NMHDR* n) -> LRESULT {
            if (n->code == LVN_ITEMCHANGED) {
                auto sel = lv_.selected();
                if (sel.size() >= 1) set_combo(cb_, label_of(choice_[unknown_[sel[0]].field]));
                return 0;
            }
            return lv_notify_passthrough(n);
        });
        refresh(true);
    }
    std::optional<FieldMapResult> result;
private:
    std::vector<UnknownField> unknown_;
    std::vector<std::pair<Str, Str>> targets_;   // label, target
    std::map<Str, Str> choice_;
    ui::ListView lv_;
    HWND cb_, skip_, fill_;
    std::function<LRESULT(NMHDR*)> lv_handler_;
    LRESULT lv_notify_passthrough(NMHDR* n) {
        // reproduce ui::ListView's virtual-data handling for this list (its handler was replaced above)
        if (n->code == LVN_GETDISPINFOW) {
            auto* d = (NMLVDISPINFOW*)n;
            if ((d->item.mask & LVIF_TEXT) && d->item.iItem < lv_.count()) {
                static std::wstring buf;
                auto& r = lv_.row(d->item.iItem);
                buf = d->item.iSubItem < (int)r.size() ? u::W(r[d->item.iSubItem]) : L"";
                lstrcpynW(d->item.pszText, buf.c_str(), d->item.cchTextMax);
            }
        } else if (n->code == NM_CUSTOMDRAW) {
            auto* cd = (NMLVCUSTOMDRAW*)n;
            if (cd->nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
            if (cd->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
                int i = (int)cd->nmcd.dwItemSpec;
                if (i % 2) cd->clrTextBk = theme.odd;
                if (i < (int)unknown_.size() && !unknown_[i].stored && choice_[unknown_[i].field].empty()) cd->clrText = ink(RGB(0x88, 0x88, 0x88));
                return CDRF_NEWFONT;
            }
        }
        return 0;
    }
    Str target_of(const Str& lab) {
        for (auto& t : targets_) if (t.first == lab) return t.second;
        return MAP_IGNORE;
    }
    Str label_of(const Str& target) {
        for (auto& t : targets_) if (t.second == target) return t.first;
        return targets_[0].first;
    }
    void refresh(bool first) {
        auto sel = lv_.selected();
        std::vector<StrVec> rows;
        for (auto& f : unknown_) {
            StrVec top;
            for (auto& [v, c] : f.top) top.push_back(v.substr(0, 22) + " (" + u::commas(c) + ")");
            rows.push_back({f.field, u::commas(f.count), f.stored ? "kept" : "-", u::join(top, ",  "), label_of(choice_[f.field])});
        }
        lv_.set_rows(rows);
        if (!first) lv_.select(sel, false);
    }
    void ok() {
        FieldMapResult r;
        r.mapping = choice_;
        r.skip = checked(skip_);
        r.fill = checked(skip_) && checked(fill_);
        result = r;
        close();
    }
};
std::optional<FieldMapResult> run_field_map(App* app, const Str& fname, int nrec, const std::vector<UnknownField>& unknown,
                                            const std::map<Str, Str>& saved) {
    FieldMapDialog d(app, fname, nrec, unknown, saved);
    d.run_modal();
    return d.result;
}

// ====================================================================== POTA / SOTA export
class PotaExportDialog : public Window {
public:
    explicit PotaExportDialog(App* app) : app_(app) {
        create("Export POTA activation logs", 640, 460, app, true, true, 520, 360);
        acts_ = pota_activations(app->log->conn.query("SELECT * FROM qso WHERE COALESCE(my_pota_ref,'')<>''"));
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        HWND intro = label("Activations found (one file per park per UTC day, named CALL@PARK-YYYYMMDD.adi, ready to upload at "
                           "pota.app). Select the ones to export:");
        root.add(intro, 0, 0, S(600), line_h() * 2 + S(6), EW, 1, 1, {0, 0, 0, S(6)});
        lv_.attach(this, listview());
        lv_.columns({"Park", "Date (UTC)", "QSOs", "Status"}, {120, 110, 70, 200});
        root.add(lv_.hwnd, 1, 0, S(600), S(250), NSEW);
        std::vector<StrVec> rows;
        for (auto& [key, qs] : acts_) {
            int n = pota_contacts(qs);
            rows.push_back({key.park, fmt_date(key.date), std::to_string(qs.size()),
                            n >= 10 ? Str("Valid (10+)") : "Not yet valid (" + std::to_string(n) + "/10)"});
            keys_.push_back(key);
        }
        std::vector<long long> ids;
        for (size_t i = 0; i < keys_.size(); i++) ids.push_back((long long)i);
        lv_.set_rows(rows, ids);
        if (!keys_.empty()) lv_.select({(int)keys_.size() - 1});
        int r = 2;
        if (acts_.empty()) {
            HWND none = label("No QSOs have 'My POTA park(s)' filled in yet.");
            color(none, RGB(0xb0, 0, 0));
            root.add(none, r++, 0, S(400), line_h() + S(4), 0);
        }
        Grid* b = root.add_grid(r, 0, EW, 1, 1, {0, S(10), 0, 0});
        b->hgap = S(6);
        HWND h = button("Hunter log (all park contacts)...", [this]() { hunter(); });
        b->add(h, 0, 0, button_w("Hunter log (all park contacts)..."), button_h(), W_);
        b->col_weight(1, 1);
        HWND sa = button("Select all", [this]() {
            std::vector<int> all;
            for (int i = 0; i < lv_.count(); i++) all.push_back(i);
            lv_.select(all, false);
        });
        b->add(sa, 0, 2, button_w("Select all"), button_h(), E_);
        HWND ex = button("Export selected...", [this]() { export_sel(); }, true);
        b->add(ex, 0, 3, button_w("Export selected...") + S(16), button_h() + S(4), E_);
        fit_window(this);
        destroy_later();
        show();
    }
private:
    App* app_;
    std::map<ActKey, std::vector<Row>> acts_;
    std::vector<ActKey> keys_;
    ui::ListView lv_;
    void export_sel() {
        std::vector<ActKey> sel;
        for (auto id : lv_.selected_ids()) sel.push_back(keys_[(size_t)id]);
        if (sel.empty()) return;
        Str folder = pick_folder(this, "Folder for POTA files");
        if (folder.empty()) return;
        Str call = u::get(app_->settings, "station_callsign");
        if (call.empty()) call = "NOCALL";
        auto out = export_pota(folder, call, acts_, sel);
        StrVec lines;
        for (auto& [p, n] : out) lines.push_back(u::basename(p) + "  (" + std::to_string(n) + " QSOs)");
        info(this, "Wrote:\n" + u::join(lines, "\n"), "POTA export");
    }
    void hunter() {
        Str path = save_file(this, "Save POTA hunter log", "ADIF|*.adi", ".adi", "pota_hunter.adi");
        if (path.empty()) return;
        auto qsos = app_->log->conn.query("SELECT * FROM qso WHERE COALESCE(pota_ref,'')<>'' ORDER BY qso_date, time_on");
        int n = write_pota_hunter(path, u::get(app_->settings, "station_callsign"), qsos);
        info(this, "Wrote " + std::to_string(n) + " park-to-park / hunter QSOs.", "POTA export");
    }
};
void open_pota_export(App* app) { new PotaExportDialog(app); }

class SotaExportDialog : public Window {
public:
    explicit SotaExportDialog(App* app) : app_(app) {
        create("Export SOTA log", 460, 250, app, false, true);
        root.margin = S(12);
        root.col_weight(1, 1);
        add_label(this, &root, 0, 0, "Log type", E_, nullptr, {0, S(4), S(8), S(4)});
        role_ = combo({"Activator (my summit)", "Chaser (their summit)", "All SOTA contacts"}, false, "Activator (my summit)",
                      [this]() { count(); });
        root.add(role_, 0, 1, edit_w(34) + S(18), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        add_label(this, &root, 1, 0, "Format", E_, nullptr, {0, S(4), S(8), S(4)});
        fmt_ = combo({"SOTA CSV V2 (sotadata upload)", "ADIF (MY_SOTA_REF / SOTA_REF)"}, false, "SOTA CSV V2 (sotadata upload)");
        root.add(fmt_, 1, 1, edit_w(34) + S(18), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        add_label(this, &root, 2, 0, "From date (" + date_hint() + ")", E_, nullptr, {0, S(4), S(8), S(4)});
        from_ = edit();
        root.add(from_, 2, 1, edit_w(14), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        add_label(this, &root, 3, 0, "To date (" + date_hint() + ")", E_, nullptr, {0, S(4), S(8), S(4)});
        to_ = edit();
        root.add(to_, 3, 1, edit_w(14), edit_h(), W_, 1, 1, {0, S(4), 0, S(4)});
        on_command(from_, [this](int code) { if (code == EN_CHANGE) count(); });
        on_command(to_, [this](int code) { if (code == EN_CHANGE) count(); });
        info_ = label("");
        color(info_, RGB(0x55, 0x55, 0x55));
        root.add(info_, 5, 0, S(300), line_h() + S(4), W_, 2, 1, {0, S(6), 0, S(6)});
        HWND ex = button("Export...", [this]() { do_export(); }, true);
        root.add(ex, 6, 1, button_w("Export...") + S(16), button_h() + S(4), E_);
        count();
        fit_window(this);
        destroy_later();
        show();
    }
private:
    App* app_;
    HWND role_, fmt_, from_, to_, info_;
    std::vector<Row> selected() {
        Str rl = combo_text(role_);
        Str role = rl == "Activator (my summit)" ? "activator" : rl == "Chaser (their summit)" ? "chaser" : "all";
        auto day = [](HWND h) { const Str t = text(h), d = parse_date(t); return d.empty() ? u::trim(u::replace_all(t, "-", "")) : d; };
        Str a = day(from_), b = day(to_);
        std::vector<Row> qs;
        for (auto& q : app_->log->conn.query("SELECT * FROM qso")) {
            Str d = u::get(q, "qso_date");
            if ((a.empty() || d >= a) && (b.empty() || d <= b)) qs.push_back(q);
        }
        return sota_select(qs, role);
    }
    void count() {
        auto qs = selected();
        std::set<Str> summits;
        for (auto& q : qs) summits.insert(!u::get(q, "my_sota_ref").empty() ? q["my_sota_ref"] : u::get(q, "sota_ref"));
        set_text(info_, std::to_string(qs.size()) + " QSOs, " + std::to_string(summits.size()) + " summit(s)");
    }
    void do_export() {
        auto qs = selected();
        if (qs.empty()) { info(this, "No matching SOTA QSOs.", "SOTA export"); return; }
        bool csv = u::starts(combo_text(fmt_), "SOTA CSV");
        Str call = u::get(app_->settings, "station_callsign");
        Str name = "sota_" + u::utc_str("%Y%m%d") + (csv ? ".csv" : ".adi");
        Str path = save_file(this, "Export SOTA log", csv ? "SOTA CSV|*.csv" : "ADIF|*.adi", csv ? ".csv" : ".adi", name);
        if (path.empty()) return;
        int n = csv ? write_sota_csv(path, call, qs) : write_sota_adif(path, call, qs);
        info(this, "Wrote " + std::to_string(n) + " QSOs to\n" + path, "SOTA export");
    }
};
void open_sota_export(App* app) { new SotaExportDialog(app); }

// ====================================================================== statistics and awards
namespace awards {
// "CW", "Phone" or "Digital" for the DXCC mode awards
Str mode_class(const Row& r) {
    Str m = u::upper(u::get(r, "mode"));
    if (m == "CW") return "CW";
    if (m == "SSB" || m == "AM" || m == "FM" || m == "DIGITALVOICE" || m == "USB" || m == "LSB" || m == "C4FM" || m == "DSTAR") return "Phone";
    return m.empty() ? "" : "Digital";
}
// WPX prefix: the ADIF PFX when there is one, else worked out from the call (CQ WPX rules: the letters and digits up to
// and including the last digit of the call; W1AW/4 -> W4; VE3/W1AW -> VE3; a call without digits gets a 0)
Str wpx(const Row& r) {
    Str p = u::upper(u::trim(u::get(r, "pfx")));
    if (!p.empty()) return p;
    Str call = u::upper(u::trim(u::get(r, "call")));
    if (call.empty()) return "";
    StrVec parts = u::split(call, '/', true);
    static const std::set<Str> skip = {"P", "M", "MM", "AM", "QRP", "A", "R", "LH"};
    Str base, extra;
    for (auto& x : parts) {
        if (skip.count(x)) continue;
        if (base.empty() || x.size() > base.size()) { if (!base.empty()) extra = base; base = x; }
        else extra = x;
    }
    auto pre = [](const Str& c) {
        size_t last = Str::npos;
        for (size_t k = 0; k < c.size(); k++) if (isdigit((unsigned char)c[k]) && k + 1 < c.size()) last = k;
        if (last == Str::npos) return c.substr(0, std::min<size_t>(2, c.size())) + "0";
        return c.substr(0, last + 1);
    };
    if (!extra.empty()) {
        if (extra.size() == 1 && isdigit((unsigned char)extra[0])) {   // W1AW/4: the call's prefix with the new digit
            Str b = pre(base);
            if (!b.empty() && isdigit((unsigned char)b.back())) b.back() = extra[0];
            return b;
        }
        bool has_digit = std::any_of(extra.begin(), extra.end(), [](char c) { return isdigit((unsigned char)c); });
        return has_digit ? extra : extra + "0";
    }
    return pre(base);
}
// POTA parks hunted: "US-1234", "US-1234,US-5678" or "US-1234@US-MI"
StrVec parks(const Row& r) {
    StrVec out;
    Str v = u::get(r, "pota_ref");
    for (auto& x : u::split(v, ',', true)) {
        Str p = u::upper(u::trim(x.substr(0, x.find('@'))));
        if (p.size() >= 4 && p.find('-') != Str::npos) out.push_back(p);
    }
    return out;
}
}  // namespace awards

class StatsWindow : public Window {
public:
    explicit StatsWindow(App* app) {
        create("Statistics & Awards", 1000, 640, app, true, true, 640, 420);
        auto rows = app->log->conn.query("SELECT * FROM qso");
        root.margin = S(8);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        std::set<Str> calls, dx_w, dx_c, st_w, st_c, grids, cqz, cqz_c, conts;
        std::vector<const Row*> us;
        StrVec dates;
        const Row* farq = nullptr;
        double fard = -1;
        std::set<Str> states(US_STATES.begin(), US_STATES.end());
        long long uploaded = 0, confirmed = 0;
        // one pass collects everything the pages need
        struct Tally { int n = 0; bool conf = false; std::set<Str> bands; Str first; };
        std::map<Str, std::vector<const Row*>> ent;     // DXCC -> its contacts
        std::map<Str, std::map<Str, int>> bandmode;     // band -> mode -> count
        std::map<Str, int> band_total;
        std::set<Str> modes_set;
        std::map<Str, Tally> zones, prefixes, islands, counties, parks;
        std::map<Str, std::map<Str, Tally>> vucc;      // band -> grid
        std::map<Str, StrVec> gmap;
        static const std::set<Str> vhf = {"6m", "4m", "2m", "1.25m", "70cm", "33cm", "23cm", "13cm", "9cm", "6cm", "3cm"};
        auto tally = [](Tally& t, const Row& r, bool conf) {
            t.n++;
            if (conf) t.conf = true;
            t.bands.insert(u::get(r, "band"));
            if (t.first.empty()) t.first = u::get(r, "call");
        };
        for (size_t i = 0; i < rows.size(); i++) {
            const Row& r = rows[i];
            bool conf = is_confirmed(r);
            calls.insert(u::get(r, "call"));
            Str dx = u::get(r, "dxcc"), band = u::get(r, "band");
            if (!dx.empty()) { dx_w.insert(dx); if (conf) dx_c.insert(dx); ent[dx].push_back(&r); }
            if ((dx == "291" || dx == "6" || dx == "110") && states.count(u::get(r, "state"))) {
                us.push_back(&r);
                st_w.insert(r.at("state"));
                if (conf) st_c.insert(r.at("state"));
                Str cn = u::trim(u::get(r, "cnty"));
                if (!cn.empty()) {
                    if (cn.find(',') == Str::npos) cn = r.at("state") + "," + cn;
                    tally(counties[u::upper(cn)], r, conf);
                }
            }
            Str g = u::upper(u::get(r, "gridsquare"));
            if (g.size() >= 4) {
                grids.insert(g.substr(0, 4));
                gmap[g.substr(0, 4)].push_back(u::get(r, "call"));
                if (vhf.count(band)) tally(vucc[band][g.substr(0, 4)], r, conf);
            }
            Str z = u::trim(u::get(r, "cqz"));
            if (!z.empty()) { cqz.insert(z); if (conf) cqz_c.insert(z); tally(zones[z], r, conf); }
            if (!u::get(r, "cont").empty()) conts.insert(u::upper(u::trim(r.at("cont"))));
            if (!u::get(r, "qso_date").empty()) dates.push_back(r.at("qso_date"));
            double d = u::to_double(u::get(r, "distance")).value_or(0);
            if (d > fard) { fard = d; farq = &r; }
            if (const Str up = u::get(r, "qrzcom_qso_upload_status"); up == "Y" || up == "M") uploaded++;
            if (conf) confirmed++;
            Str m = adif_to_display_mode(u::get(r, "mode"), u::get(r, "submode"));
            modes_set.insert(m);
            bandmode[band][m]++;
            band_total[band]++;
            Str px = awards::wpx(r);
            if (!px.empty()) tally(prefixes[px], r, conf);
            Str io = u::upper(u::trim(u::get(r, "iota")));
            if (!io.empty()) tally(islands[io], r, conf);
            for (auto& pk : awards::parks(r)) tally(parks[pk], r, conf);
        }
        std::sort(dates.begin(), dates.end());
        auto wc = [](size_t w, size_t c) { return std::to_string(w) + " / " + std::to_string(c); };
        auto confs = [](const std::map<Str, Tally>& m) { size_t n = 0; for (auto& [k, t] : m) n += t.conf; return n; };
        std::vector<std::pair<Str, Str>> lines = {
            {"Total QSOs", u::commas((long long)rows.size())}, {"Unique callsigns", u::commas((long long)calls.size())},
            {"DXCC entities worked / confirmed", wc(dx_w.size(), dx_c.size())},
            {"US states worked / confirmed (WAS)", wc(st_w.size(), st_c.size()) + " of 50"},
            {"CQ zones worked / confirmed (WAZ)", wc(cqz.size(), cqz_c.size()) + " of 40"},
            {"WPX prefixes worked / confirmed", wc(prefixes.size(), confs(prefixes))},
            {"IOTA groups worked / confirmed", wc(islands.size(), confs(islands))},
            {"US counties worked / confirmed", wc(counties.size(), confs(counties)) + " of 3,077"},
            {"POTA parks hunted", u::commas((long long)parks.size())},
            {"Continents worked", std::to_string(conts.size()) + " of 6"},
            {"Grid squares (4-char) worked", u::commas((long long)grids.size())},
            {"Uploaded to QRZ", u::commas(uploaded)}, {"QSL confirmed QSOs", u::commas(confirmed)},
            {"First QSO", dates.empty() ? "-" : fmt_date(dates.front())}, {"Latest QSO", dates.empty() ? "-" : fmt_date(dates.back())}};
        if (farq && !u::get(*farq, "distance").empty())
            lines.push_back({"Longest distance", u::get(*farq, "call") + " - " + fmt_dist(fard, u::get(app->settings, "units", "mi"))});

        StrVec modes(modes_set.begin(), modes_set.end());
        StrVec bands;
        for (auto& b : BAND_NAMES()) if (band_total.count(b)) bands.push_back(b);
        pages_ = make_pages(this, &root, 0, {"Summary", "Band / Mode", "DXCC (" + std::to_string(dx_w.size()) + ")", "DXCC band / mode",
                                             "WAS (" + std::to_string(st_w.size()) + "/50)", "WAZ (" + std::to_string(cqz.size()) + "/40)",
                                             "WPX (" + std::to_string(prefixes.size()) + ")", "VUCC", "IOTA (" + std::to_string(islands.size()) + ")",
                                             "Counties (" + std::to_string(counties.size()) + ")", "POTA parks (" + std::to_string(parks.size()) + ")",
                                             "Grids (" + std::to_string(grids.size()) + ")"});
        // summary
        Grid* s = pages_.pages[0];
        for (size_t i = 0; i < lines.size(); i++) {
            add_label(this, s, (int)i, 0, lines[i].first + ":", E_, nullptr, {S(6), S(2), S(6), S(2)});
            HWND v = label(lines[i].second, f_bold, SS_CENTERIMAGE);
            s->add(v, (int)i, 1, text_w(lines[i].second, f_bold) + S(8), edit_h(), W_, 1, 1, {0, S(2), 0, S(2)});
        }
        s->col_weight(2, 1);
        s->row_weight((int)lines.size(), 1);
        auto band_list = [](const std::set<Str>& have) {
            StrVec out;
            for (auto& b : BAND_NAMES()) if (have.count(b)) out.push_back(b);
            return u::join(out, " ");
        };
        auto bands_of = [&](const std::vector<const Row*>& rs) {
            std::set<Str> have;
            for (auto* x : rs) have.insert(u::get(*x, "band"));
            return band_list(have);
        };
        // band / mode counts
        {
            StrVec heads = {"Band"};
            std::vector<int> widths = {70};
            for (auto& m : modes) { heads.push_back(m); widths.push_back(60); }
            heads.push_back("Total");
            widths.push_back(70);
            std::vector<StrVec> data;
            for (auto& b : bands) {
                StrVec row = {b};
                for (auto& m : modes) {
                    int n = bandmode[b].count(m) ? bandmode[b][m] : 0;
                    row.push_back(n ? std::to_string(n) : "");
                }
                row.push_back(std::to_string(band_total[b]));
                data.push_back(row);
            }
            add_list(1, heads, widths, data);
        }
        std::vector<std::pair<Str, Str>> order;   // DXCC entities by name
        for (auto& [d, rs] : ent) order.push_back({u::get(*rs[0], "country"), d});
        std::sort(order.begin(), order.end());
        // DXCC
        {
            std::vector<StrVec> data;
            for (auto& [country, d] : order) {
                auto& rs = ent[d];
                bool conf = false;
                for (auto* x : rs) if (is_confirmed(*x)) conf = true;
                data.push_back({d, country, std::to_string(rs.size()), bands_of(rs), conf ? "Yes" : ""});
            }
            add_list(2, {"DXCC", "Entity", "QSOs", "Bands", "Confirmed"}, {60, 220, 60, 300, 80}, data);
        }
        // DXCC band / mode: C = confirmed, W = worked
        {
            static const StrVec cb = {"160m", "80m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m", "2m"};
            StrVec heads = {"Entity", "Mixed", "CW", "Phone", "Digital"};
            std::vector<int> widths = {200, 52, 44, 52, 56};
            for (auto& b : cb) { heads.push_back(b); widths.push_back(44); }
            std::map<Str, int> wcount, ccount;   // column -> entities worked / confirmed
            std::vector<StrVec> data;
            for (auto& [country, d] : order) {
                std::map<Str, char> st;   // column -> 'W' or 'C'
                for (auto* x : ent[d]) {
                    bool cf = is_confirmed(*x);
                    for (const Str& col : {Str("Mixed"), awards::mode_class(*x), u::get(*x, "band")}) {
                        if (col.empty()) continue;
                        char& c = st[col];
                        if (cf) c = 'C';
                        else if (c != 'C') c = 'W';
                    }
                }
                StrVec row = {country};
                for (size_t k = 1; k < heads.size(); k++) {
                    char c = st.count(heads[k]) ? st[heads[k]] : 0;
                    row.push_back(c ? Str(1, c) : "");
                    if (c) wcount[heads[k]]++;
                    if (c == 'C') ccount[heads[k]]++;
                }
                data.push_back(row);
            }
            StrVec tot = {"TOTAL worked / confirmed"};
            for (size_t k = 1; k < heads.size(); k++) tot.push_back(std::to_string(wcount[heads[k]]) + "/" + std::to_string(ccount[heads[k]]));
            data.insert(data.begin(), tot);
            add_list(3, heads, widths, data, "C = confirmed, W = worked, not confirmed.  DXCC needs 100 confirmed in a column "
                                             "(band awards: 100 per band; 5-Band DXCC: 80, 40, 20, 15 and 10 m).");
        }
        // WAS
        {
            std::vector<StrVec> data;
            for (auto& st : US_STATES) {
                std::vector<const Row*> rs;
                for (auto* x : us) if (u::get(*x, "state") == st) rs.push_back(x);
                Str status = st_c.count(st) ? "Confirmed" : st_w.count(st) ? "Worked" : "NEEDED";
                data.push_back({st, rs.empty() ? "" : std::to_string(rs.size()), status, bands_of(rs)});
            }
            add_list(4, {"State", "QSOs", "Status", "Bands"}, {60, 60, 110, 400}, data);
        }
        // tally pages: worked / confirmed / bands / first station
        auto tally_rows = [&](const std::map<Str, Tally>& m) {
            std::vector<StrVec> data;
            for (auto& [k, t] : m) data.push_back({k, std::to_string(t.n), t.conf ? "Confirmed" : "Worked", band_list(t.bands), t.first});
            return data;
        };
        // WAZ: all 40 zones
        {
            std::vector<StrVec> data;
            for (int z = 1; z <= 40; z++) {
                Str k = std::to_string(z);
                auto it = zones.find(k);
                if (it == zones.end()) it = zones.find(u::fmt("%02d", z));
                if (it == zones.end()) data.push_back({k, "", "NEEDED", "", ""});
                else data.push_back({k, std::to_string(it->second.n), it->second.conf ? "Confirmed" : "Worked", band_list(it->second.bands), it->second.first});
            }
            add_list(5, {"Zone", "QSOs", "Status", "Bands", "First worked"}, {60, 60, 100, 360, 120}, data,
                     "CQ Worked All Zones: all 40 CQ zones confirmed.");
        }
        add_list(6, {"Prefix", "QSOs", "Status", "Bands", "First worked"}, {80, 60, 100, 360, 120}, tally_rows(prefixes),
                 "CQ WPX: 300 confirmed prefixes for the Mixed award. From the WPX Prefix field, or worked out from the call.");
        // VUCC: 6 m and up, grids per band
        {
            std::vector<StrVec> data;
            static const std::map<Str, int> need = {{"6m", 100}, {"2m", 100}, {"1.25m", 50}, {"70cm", 50}, {"33cm", 25}, {"23cm", 25}};
            for (auto& b : BAND_NAMES()) {
                if (!vucc.count(b)) continue;
                auto& m = vucc[b];
                size_t c = confs(m);
                Str nd = need.count(b) ? std::to_string(need.at(b)) : "10";
                data.push_back({b, std::to_string(m.size()), std::to_string(c), nd, ""});
                for (auto& [g, t] : m) data.push_back({"", g, t.conf ? "Confirmed" : "Worked", "", t.first});
            }
            add_list(7, {"Band", "Grids", "Confirmed", "Award needs", "Station"}, {70, 70, 90, 100, 140}, data,
                     "VHF/UHF Century Club: confirmed 4-character grid squares on each band from 6 m up.");
        }
        add_list(8, {"IOTA", "QSOs", "Status", "Bands", "First worked"}, {80, 60, 100, 360, 120}, tally_rows(islands),
                 "Islands On The Air: 100 confirmed island groups for the first award. From the IOTA field.");
        add_list(9, {"County", "QSOs", "Status", "Bands", "First worked"}, {160, 60, 100, 320, 120}, tally_rows(counties),
                 "USA-CA: all 3,077 US counties. From the County field (state,county).");
        add_list(10, {"Park", "QSOs", "Status", "Bands", "First worked"}, {90, 60, 100, 360, 120}, tally_rows(parks),
                 "POTA hunter: parks worked, from the POTA Ref field. The official totals are kept at pota.app.");
        // grids
        {
            std::vector<StrVec> data;
            for (auto& [g, cs] : gmap) {
                std::set<Str> uniq(cs.begin(), cs.end());
                Str st = u::join(StrVec(uniq.begin(), uniq.end()), " ");
                data.push_back({g, std::to_string(cs.size()), st.substr(0, 300)});
            }
            add_list(11, {"Grid", "QSOs", "Stations"}, {70, 60, 500}, data);
        }
        hook_pages(this, &pages_);
        pages_.select(0);
        destroy_later();
        show();
    }
private:
    Pages pages_;
    std::vector<std::unique_ptr<ui::ListView>> lists_;
    void add_list(int page, const StrVec& heads, const std::vector<int>& widths, const std::vector<StrVec>& data, const Str& note = "") {
        auto lv = std::make_unique<ui::ListView>();
        lv->attach(this, listview());
        lv->columns(heads, widths);
        lv->set_rows(data);
        Grid* g = pages_.pages[page];
        g->col_weight(0, 1);
        int r = 0;
        if (!note.empty()) {
            HWND h = label(note, f_small, SS_NOPREFIX | SS_ENDELLIPSIS);
            color(h, GREY);
            g->add(h, r++, 0, S(400), line_h(f_small) + S(4), EW, 1, 1, {0, 0, 0, S(4)});
        }
        g->row_weight(r, 1);
        g->add(lv->hwnd, r, 0, S(400), S(300), NSEW);
        lists_.push_back(std::move(lv));
    }
};
void open_stats(App* app) { new StatsWindow(app); }
