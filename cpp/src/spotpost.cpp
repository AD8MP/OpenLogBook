// Right-click a logged contact > Spot this station, or F3 for the last contact: post a spot to POTA (pota.app) and/or a DX cluster node.
// SOTA is not posted directly (the SOTA API's terms require approval for programs like this one), and WWFF's
// Spotline needs a key from its administrator; their references go into the DX cluster spot instead.
#include "app.h"
#include "net.h"
#include "clusters.h"
#include "bands.h"
#include "datasources.h"
#include <cmath>
#include <algorithm>
#include <regex>
using namespace ui;

namespace {
struct SpotJob {
    Str call, khz, mode, park, others_csv, cluster_text, note, spotter;
    bool pota = false, cluster = false;
    ClusterNode node;
    Str login;
};

Str khz_text(double mhz) {   // 14.0625 -> "14062.5", 14.074 -> "14074"
    Str s = u::fmt("%.1f", mhz * 1000);
    if (u::ends(s, ".0")) s.resize(s.size() - 2);
    return s;
}

const int NOTE_MOST = 200;
// "S 59 / R 57, TNX 73", short because most clusters show about 30 characters, and the references of the station, if it has any
Str thanks_note(const Row& q, const StrVec& parks) {
    StrVec rst;
    for (auto& [k, t] : {std::pair<const char*, const char*>{"rst_sent", "S "}, {"rst_rcvd", "R "}}) {
        const Str v = u::trim(u::get(q, k));
        if (!v.empty()) rst.push_back(t + v);
    }
    Str note = rst.empty() ? Str("TNX 73") : u::join(rst, " / ") + ", TNX 73";
    std::vector<std::pair<Str, StrVec>> all = {{"POTA", parks}};
    for (auto& [name, k] : {std::pair<const char*, const char*>{"SOTA", "sota_ref"}, {"WWFF", "wwff_ref"}}) {
        StrVec v;
        for (auto& r : u::split(u::upper(u::replace_all(u::replace_all(u::get(q, k), ";", ","), " ", ",")), ',', true))
            if (std::find(v.begin(), v.end(), r) == v.end()) v.push_back(r);
        all.push_back({name, v});
    }
    static const std::regex tile("Tiles on the Air ([A-R]{2}[0-9]{2}[A-X]{2})", std::regex::icase);   // kept in the comment
    StrVec tiles;
    const Str comment = u::get(q, "comment");
    for (std::sregex_iterator i(comment.begin(), comment.end(), tile), end; i != end; ++i) {
        const Str r = u::upper((*i)[1].str());
        if (std::find(tiles.begin(), tiles.end(), r) == tiles.end()) tiles.push_back(r);
    }
    all.push_back({"TOTA", tiles});
    StrVec parts;
    for (auto& [name, v] : all) if (!v.empty()) parts.push_back(name + " " + u::join(v, ", "));
    return parts.empty() ? note : note + " " + u::join(parts, "; ");
}

// POTA: what the pota.app website itself sends
Str post_pota(const SpotJob& j) {
    Json o = Json::object();
    o["activator"] = Json(j.call);
    o["spotter"] = Json(j.spotter);
    o["frequency"] = Json(j.khz);
    o["reference"] = Json(j.park);
    o["mode"] = Json(j.mode);
    o["source"] = Json(Str("OpenLogBook"));
    o["comments"] = Json(j.note);
    if (!j.others_csv.empty()) o["otherReferences"] = Json::from(u::split(j.others_csv, ',', true));
    Str url = u::env("HAMLOG_POTA_SPOT_URL");   // for testing against a local server only
    if (url.empty()) url = "https://api.pota.app/spot";
    HttpResult r = http_request("POST", url, o.dump(), {"Content-Type: application/json"}, 15000);
    if (r.ok()) return "";
    if (!r.status) return r.error.empty() ? "no answer from pota.app" : r.error;
    Str why = u::trim(r.body).substr(0, 200);
    return "pota.app refused it (" + std::to_string(r.status) + (why.empty() ? Str(")") : "): " + why);
}

class SpotDialog : public Window {
public:
    SpotDialog(App* app, const Row& q) : app_(app), q_(q) {
        Str call = u::get(q, "call");
        create("Spot " + call, 560, 420, app, false, true);
        root.margin = S(12);
        root.col_weight(1, 1);
        const Settings& s = app->settings;
        int r = 0;
        auto lab = [&](const Str& t) { root.add(label(t, nullptr, SS_CENTERIMAGE), r, 0, text_w(t) + S(10), edit_h(), W_); };
        auto info_row = [&](const Str& t, const Str& v) {
            lab(t);
            HWND h = label(v, f_bold, SS_CENTERIMAGE | SS_NOPREFIX);
            root.add(h, r++, 1, S(300), edit_h(), EW, 1, 1, {0, S(3), 0, S(3)});
        };
        info_row("Station", call);
        info_row("Logged", fmt_date(u::get(q, "qso_date")) + "  " + fmt_time(u::get(q, "time_on")) + " UTC");
        lab("Frequency (" + freq_unit() + ")");
        freq_ = edit(fmt_freq(u::get(q, "freq")));
        root.add(freq_, r++, 1, edit_w(12), edit_h(), W_, 1, 1, {0, S(3), 0, S(3)});
        lab("Mode");
        mode_ = edit(adif_to_display_mode(u::get(q, "mode"), u::get(q, "submode")));
        root.add(mode_, r++, 1, edit_w(12), edit_h(), W_, 1, 1, {0, S(3), 0, S(3)});
        // their references: every POTA park, and the SOTA / WWFF ones for the cluster note
        for (auto& p : u::split(u::upper(u::replace_all(u::replace_all(u::get(q, "pota_ref"), ";", ","), " ", ",")), ',', true)) {
            Str ref = first_pota_park(p);
            if (!ref.empty() && std::find(parks_.begin(), parks_.end(), ref) == parks_.end()) parks_.push_back(ref);
        }
        sota_ = u::upper(u::trim(u::get(q, "sota_ref")));
        wwff_ = u::upper(u::trim(u::get(q, "wwff_ref")));
        if (!parks_.empty()) info_row(parks_.size() > 1 ? "Parks" : "Park", u::join(parks_, ", "));
        if (!sota_.empty()) info_row("Summit", sota_);
        if (!wwff_.empty()) info_row("WWFF", wwff_);
        lab("Note");
        note_ = edit(thanks_note(q, parks_));
        SendMessageW(note_, EM_LIMITTEXT, NOTE_MOST, 0);
        root.add(note_, r++, 1, S(440), edit_h(), EW, 1, 1, {0, S(3), 0, S(3)});
        HWND nh = label("Change it as you like, for example \"QSY to 14.244\"", f_small);
        color(nh, RGB(0x66, 0x66, 0x66));
        root.add(nh, r++, 1, S(300), line_h(f_small), EW);
        lab("Send to");
        Grid* to = root.add_grid(r++, 1, W_, 1, 1, {0, S(6), 0, S(3)});
        to->hgap = S(14);
        pota_ = check("POTA (pota.app)", !parks_.empty(), [this]() { update(); });
        to->add(pota_, 0, 0, text_w("POTA (pota.app)") + S(26), edit_h(), W_);
        ui::enable(pota_, !parks_.empty());
        nodes_ = load_clusters(s);
        cluster_ = check("DX cluster", parks_.empty() && !nodes_.empty(), [this]() { update(); });
        to->add(cluster_, 0, 1, text_w("DX cluster") + S(26), edit_h(), W_);
        ui::enable(cluster_, !nodes_.empty());
        // the one used last, else the first that is turned on
        StrVec names;
        Str last = u::get(s, "spot_cluster"), pick;
        for (auto& n : nodes_) {
            names.push_back(n.name);
            if (n.name == last) pick = n.name;
        }
        for (auto& n : nodes_) if (pick.empty() && n.on) pick = n.name;
        if (pick.empty() && !names.empty()) pick = names[0];
        node_ = combo(names, false, pick, [this]() { update(); });
        to->add(node_, 0, 2, edit_w(16) + S(18), edit_h(), W_);
        preview_ = label("", f_mono_small, SS_NOPREFIX);
        root.add(preview_, r++, 0, S(500), line_h(f_mono_small) * 6 + S(4), EW, 2, 1, {0, S(8), 0, 0});
        Str why = "SOTA and WWFF spots cannot be sent to those sites from here; use the DX cluster for them.";
        HWND sw = label(why, f_small);
        color(sw, RGB(0x66, 0x66, 0x66));
        root.add(sw, r++, 0, S(500), line_h(f_small) * 2 + S(2), EW, 2, 1, {0, S(4), 0, 0});
        Grid* b = root.add_grid(r++, 0, EW, 2, 1, {0, S(12), 0, 0});
        b->hgap = S(6);
        b->col_weight(0, 1);
        b->add(button("Cancel", [this]() { close(); }), 0, 1, button_w("Cancel"), button_h(), E_);
        go_ = button("Spot", [this]() { send(); }, true);
        b->add(go_, 0, 2, button_w("Spot") + S(24), button_h() + S(4), E_);
        for (HWND h : {freq_, mode_, note_}) on_command(h, [this](int code) { if (code == EN_CHANGE) update(); });
        on_enter = [this]() { send(); };
        update();
        fit_window(this);
        destroy_later();
        show();
        SetFocus(note_);
        SendMessageW(note_, EM_SETSEL, 0, 0);                  // its beginning shows, and typing does not replace it
    }

private:
    App* app_;
    Row q_;
    StrVec parks_;
    Str sota_, wwff_;
    std::vector<ClusterNode> nodes_;
    HWND node_, freq_, mode_, note_, pota_, cluster_, preview_, go_;
    bool busy_ = false;

    static void fit_window(Window* w) {
        SIZE need = w->root.measure();
        RECT wr{0, 0, need.cx, need.cy};
        AdjustWindowRectEx(&wr, GetWindowLongW(w->hwnd, GWL_STYLE), FALSE, GetWindowLongW(w->hwnd, GWL_EXSTYLE));
        SetWindowPos(w->hwnd, nullptr, 0, 0, wr.right - wr.left, wr.bottom - wr.top, SWP_NOMOVE | SWP_NOZORDER);
        if (HWND o = GetWindow(w->hwnd, GW_OWNER)) if (Window* ow = Window::from(o)) w->center_on(ow);
    }
    Str cluster_text() { return u::trim(text(note_)); }
    Str pota_text() { return u::trim(text(note_)); }
    void update() {
        auto mhz = u::to_double(freq_typed(text(freq_), u::get(q_, "freq")));   // clusters and POTA take kHz
        Str f = mhz ? khz_text(*mhz) : u::trim(text(freq_)), call = u::get(q_, "call");
        StrVec lines;
        if (checked(pota_)) lines.push_back("POTA comment:  " + pota_text());
        if (checked(cluster_)) {
            Str c = cluster_text();
            lines.push_back("Cluster line:  DX " + f + " " + call + (c.empty() ? "" : " " + c) +
                            (c.size() > 30 ? "   (most clusters show about 30 characters)" : ""));
        }
        set_text(preview_, u::join(lines, "\n"));
        ui::enable(node_, checked(cluster_));
        ui::enable(go_, !busy_ && (checked(pota_) || checked(cluster_)));
    }
    void send() {
        if (busy_ || !(checked(pota_) || checked(cluster_))) return;
        const Settings& s = app_->settings;
        SpotJob j;
        j.call = u::upper(u::get(q_, "call"));
        j.spotter = u::upper(u::trim(u::get(s, "spot_call")));
        if (j.spotter.empty()) j.spotter = u::upper(u::trim(u::get(s, "station_callsign")));
        if (j.spotter.empty()) { warn(this, "Enter your callsign in Settings > Station or Settings > Spotting first."); return; }
        auto f = u::to_double(freq_typed(text(freq_), u::get(q_, "freq")));
        if (!f || freq_to_band(*f).empty()) { warn(this, "Enter the frequency in " + freq_unit() + ", within an amateur band (for example " + freq_text(14.25) + ")."); return; }
        j.khz = khz_text(*f);
        j.mode = u::upper(u::trim(text(mode_)));
        j.note = u::trim(text(note_));
        j.pota = checked(pota_);
        j.cluster = checked(cluster_);
        if (j.pota) {
            if (j.mode.empty()) { warn(this, "POTA needs the mode."); return; }
            if (j.note.empty()) { warn(this, "POTA needs a note with the spot."); SetFocus(note_); return; }
            j.note = pota_text();
            j.park = parks_[0];
            j.others_csv = u::join(StrVec(parks_.begin() + 1, parks_.end()), ",");
        }
        if (j.cluster) {
            for (auto& n : nodes_) if (n.name == combo_text(node_)) j.node = n;
            j.login = cluster_login(j.node, s);
            j.cluster_text = cluster_text();
        }
        // spots are for stations on the air now
        Str d = u::get(q_, "qso_date"), tm = u::get(q_, "time_on") + "000000";
        if (d.size() == 8) {
            u::DT x;
            x.year = std::stoi(d.substr(0, 4)); x.mon = std::stoi(d.substr(4, 2)); x.day = std::stoi(d.substr(6, 2));
            x.hour = std::stoi(tm.substr(0, 2)); x.min = std::stoi(tm.substr(2, 2)); x.sec = 0;
            int64_t mins = (u::to_epoch(u::utc_now()) - u::to_epoch(x)) / 60;
            if (mins > 60) {
                Str ago = mins < 48 * 60 ? std::to_string(mins / 60) + " hours" : std::to_string(mins / 1440) + " days";
                if (!ask(this, "This contact was logged " + ago + " ago.\n\nA spot tells others the station is on the air now. "
                               "Spot it anyway?")) return;
            }
        }
        Str where = j.pota && j.cluster ? "POTA and the DX cluster " + j.node.name : j.pota ? Str("POTA") : "the DX cluster " + j.node.name;
        if (!ask(this, "Send this spot to " + where + "?\n\n" + j.call + " on " + freq_text(*f) + " " + freq_unit() + " " + j.mode +
                           (j.pota ? "\nPark: " + j.park : Str()) + (j.note.empty() ? Str() : "\nNote: " + j.note) +
                           "\n\nSpotted by " + (j.cluster ? j.login : j.spotter) + ". A spot is public and cannot be taken back.")) return;
        if (j.cluster) {
            app_->settings["spot_cluster"] = j.node.name;
            app_->log->set_settings({{"spot_cluster", j.node.name}});
        }
        busy_ = true;
        update();
        set_text(go_, "Sending...");
        HWND me = hwnd;
        using R = std::pair<Str, Str>;   // POTA result, cluster result ("" = sent; "-" = not asked)
        run_bg<R>(
            [j]() { return R{j.pota ? post_pota(j) : "-", j.cluster ? cluster_post(j.node, j.login, j.khz, j.call, j.cluster_text) : "-"}; },
            [this, me, j](R r) {
                if (!IsWindow(me) || Window::from(me) != this) return;
                busy_ = false;
                set_text(go_, "Spot");
                update();
                StrVec lines;
                bool all_ok = true;
                for (auto& [name, res] : {std::pair<Str, Str>{"POTA", r.first}, {"DX cluster " + j.node.name, r.second}}) {
                    if (res == "-") continue;
                    lines.push_back(name + ": " + (res.empty() ? Str("spotted") : res));
                    if (!res.empty()) all_ok = false;
                }
                app_->status("Spot of " + j.call + " - " + u::join(lines, "; "));
                if (all_ok) { info(this, u::join(lines, "\n"), "Spot sent"); close(); }
                else warn(this, u::join(lines, "\n"), "Spot");
            });
    }
};
}  // namespace

void open_spot_dialog(App* app, const std::vector<long long>& ids) {
    if (ids.empty()) { info(app, "Highlight a contact in the log first."); return; }
    auto q = app->log->get_qso(ids[0]);
    if (!q) return;
    new SpotDialog(app, *q);
}
// F3: the last contact. On a log shared with others it is the last one of this computer, once it has logged one.
void spot_last_contact(App* app, long long mine) {
    try {
        const Str net = u::get(app->settings, "net_mode");
        std::optional<Row> q;
        if (mine && (net == "client" || net == "server")) q = app->log->get_qso(mine);
        if (!q) q = app->log->conn.one("SELECT * FROM qso ORDER BY qso_date DESC, time_on DESC, id DESC LIMIT 1");
        if (!q) { info(app, "There is no contact in the log to spot yet."); return; }
        new SpotDialog(app, *q);
    } catch (std::exception& e) { warn(app, Str("The last contact could not be read: ") + e.what()); }
}
