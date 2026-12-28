// Tools > Who hears me: the stations that heard this station's signal, on the world map, from PSKReporter (reception
// reports for digital modes, checked every 5 minutes as PSKReporter asks) and the Reverse Beacon Network (CW, RTTY and
// FT8/FT4 skimmers, a telnet feed logged in with the station's callsign, only while the window is open).
#include "app.h"
#include "net.h"
#include "mapview.h"
#include "datasources.h"
#include <regex>
#include <thread>
#include <atomic>
#include <mutex>
#include <cmath>

using namespace ui;

namespace {
struct Heard {
    Str rx, src, band, mode, grid;   // the receiving station, "PSKReporter" or "RBN"
    double mhz = 0, lat = 0, lon = 0;
    int snr = 0, wpm = 0;
    bool approx = false;
    int64_t t = 0;
};

// the RBN feed on one port, in its own thread; it stops when `stop` is set (the window closed)
struct RbnLink {
    std::atomic<bool> stop{false};
    std::atomic<int> state{0};   // 0 connecting, 1 connected, 2 failed (retrying)
};

Str attr(const Str& tag, const Str& name) {
    Str k = " " + name + "=\"";
    size_t a = tag.find(k);
    if (a == Str::npos) return "";
    a += k.size();
    size_t b = tag.find('"', a);
    return b == Str::npos ? "" : u::xml_unescape(tag.substr(a, b - a));
}

class Hears {
public:
    explicit Hears(App* app) : app_(app) {
        call_ = u::upper(u::trim(u::get(app->settings, "station_callsign")));
        window_min_ = (int)u::to_int(u::get(app->settings, "hears_window", "60")).value_or(60);
        use_psk_ = u::get(app->settings, "hears_psk", "1") == "1";
        use_rbn_ = u::get(app->settings, "hears_rbn", "1") == "1";
        mw_ = new MapWindow(app, true);
        mw_->group_legend = true;
        mw_->home = grid_to_latlon(app->my_grid());
        mw_->home_call = call_;
        mw_->units = u::get(app->settings, "units", "mi");
        mw_->on_gone = [this]() { gone(); };
        HMENU bar = CreateMenu(), fm = CreatePopupMenu(), vm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 501, L"Check PSKReporter now");
        AppendMenuW(fm, MF_STRING, 502, L"Clear the map");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 503, L"Close");
        AppendMenuW(vm, MF_STRING, 511, L"Last 15 minutes");
        AppendMenuW(vm, MF_STRING, 512, L"Last hour");
        AppendMenuW(vm, MF_STRING, 513, L"Last 6 hours");
        AppendMenuW(vm, MF_STRING, 514, L"Last 24 hours");
        AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(vm, MF_STRING, 521, L"PSKReporter (digital modes)");
        AppendMenuW(vm, MF_STRING, 522, L"Reverse Beacon Network (CW, RTTY, FT8)");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"Show");
        SetMenu(mw_->hwnd, bar);
        menu_ = vm;
        mw_->on_menu(501, [this]() { poll_psk(true); });
        mw_->on_menu(502, [this]() { heard_.clear(); show(); });
        mw_->on_menu(503, [this]() { mw_->close(); });
        int mins[] = {15, 60, 360, 1440};
        for (int i = 0; i < 4; i++) {
            int m = mins[i];
            mw_->on_menu(511 + i, [this, m]() {
                bool more = m > window_min_;
                window_min_ = m;
                save("hears_window", std::to_string(m));
                if (more) poll_psk(true);   // reports from further back
                show();
            });
        }
        mw_->on_menu(521, [this]() { use_psk_ = !use_psk_; save("hears_psk", use_psk_ ? "1" : "0"); if (use_psk_) poll_psk(true); show(); });
        mw_->on_menu(522, [this]() { use_rbn_ = !use_rbn_; save("hears_rbn", use_rbn_ ? "1" : "0"); rbn_apply(); show(); });
        if (call_.empty()) {
            mw_->update_points({}, "Enter your callsign in Settings > Station first.", true);
            return;
        }
        mw_->set_timer(15 * 1000, [this]() { tick(); });
        rbn_apply();
        poll_psk(false);
        show();
    }
    void raise() { mw_->raise(); }

private:
    App* app_;
    MapWindow* mw_;
    HMENU menu_ = nullptr;
    Str call_;
    int window_min_ = 60;
    bool use_psk_ = true, use_rbn_ = true;
    std::map<Str, Heard> heard_;       // newest report per receiver, band and source
    double psk_at_ = -1e9;             // last PSKReporter request (mono seconds)
    bool psk_busy_ = false;
    Str psk_msg_;
    std::vector<std::shared_ptr<RbnLink>> rbn_;
    int64_t psk_last_report_ = 0;

    void save(const Str& k, const Str& v) {
        app_->settings[k] = v;
        app_->log->set_settings({{k, v}});
    }
    void gone();
    void tick() {
        if (use_psk_ && u::mono_seconds() - psk_at_ >= 5 * 60) poll_psk(false);
        show();
    }
    void add(const Heard& h) {
        Str key = h.rx + "|" + h.band + "|" + h.src;
        auto it = heard_.find(key);
        if (it == heard_.end() || it->second.t <= h.t) heard_[key] = h;
    }
    // PSKReporter: at most one request every 5 minutes (their rule); "now" still waits out the 5 minutes
    void poll_psk(bool now) {
        if (!use_psk_ || psk_busy_ || call_.empty()) return;
        double since = u::mono_seconds() - psk_at_;
        if (since < 5 * 60) {
            if (now) {
                psk_msg_ = u::fmt("PSKReporter allows one check every 5 minutes: next in %d min.", (int)std::ceil((5 * 60 - since) / 60));
                show();
            }
            return;
        }
        psk_at_ = u::mono_seconds();
        psk_busy_ = true;
        psk_msg_ = "Asking PSKReporter...";
        Str base = u::env("HAMLOG_PSK_URL").empty() ? Str("https://retrieve.pskreporter.info/query") : u::env("HAMLOG_PSK_URL");
        Str url = base + "?senderCallsign=" + u::url_encode(call_) + "&flowStartSeconds=-" + std::to_string(window_min_ * 60) + "&rronly=1";
        HWND me = mw_->hwnd;
        Hears* self = this;
        run_bg<HttpResult>([url]() { return http_get(url, 45000); }, [self, me](HttpResult r) {
            if (!IsWindow(me) || g_self != self) return;
            self->psk_done(r);
        });
        show();
    }
    void psk_done(const HttpResult& r) {
        psk_busy_ = false;
        if (!r.ok()) {
            psk_msg_ = r.status == 503 || r.status == 429 ? "PSKReporter is busy; trying again in 5 minutes."
                                                          : "PSKReporter could not be reached" + Str(r.status ? u::fmt(" (HTTP %d)", r.status) : "") + ".";
            show();
            return;
        }
        int n = 0;
        size_t pos = 0;
        while ((pos = r.body.find("<receptionReport ", pos)) != Str::npos) {
            size_t end = r.body.find('>', pos);
            if (end == Str::npos) break;
            Str tg = r.body.substr(pos, end - pos);
            pos = end;
            Heard h;
            h.src = "PSKReporter";
            h.rx = u::upper(attr(tg, "receiverCallsign"));
            h.grid = attr(tg, "receiverLocator");
            h.mhz = u::to_double(attr(tg, "frequency")).value_or(0) / 1e6;
            h.mode = attr(tg, "mode");
            h.snr = (int)u::to_int(attr(tg, "sNR")).value_or(0);
            h.t = u::to_int(attr(tg, "flowStartSeconds")).value_or(0);
            auto ll = grid_to_latlon(h.grid);
            if (h.rx.empty() || !ll) continue;
            h.lat = ll->lat;
            h.lon = ll->lon;
            h.approx = h.grid.size() < 6;
            h.band = freq_to_band(h.mhz);
            add(h);
            n++;
        }
        psk_msg_ = u::fmt("PSKReporter: %d report(s) at ", n) + u::utc_str("%H:%M") + "Z.";
        show();
    }
    void rbn_apply();
    static void rbn_thread(std::shared_ptr<RbnLink> link, App* app, Str call, Str host, int port);
public:
    static Hears* g_self;
    void rbn_heard(const Heard& h) { if (use_rbn_) { add(h); show(); } }
    void show() {
        int64_t now = u::to_epoch(u::utc_now()), oldest = now - window_min_ * 60;
        std::vector<MapPoint> pts;
        int psk = 0, rbn = 0;
        Str units = mw_->units;
        for (auto& [k, h] : heard_) {
            if (h.t < oldest || (h.src == "PSKReporter" && !use_psk_) || (h.src == "RBN" && !use_rbn_)) continue;
            (h.src == "RBN" ? rbn : psk)++;
            MapPoint p;
            p.call = h.rx;
            p.lat = h.lat;
            p.lon = h.lon;
            p.approx = h.approx;
            p.band = h.band;
            p.group = h.band.empty() ? "?" : h.band;
            p.color = map_band_color(h.band);
            int64_t age = std::max<int64_t>(0, now - h.t);
            p.alpha = (BYTE)std::lround(255 - 150 * std::min(1.0, (double)age / (window_min_ * 60)));
            p.lines.push_back(freq_text(h.mhz) + " " + freq_unit() + " " + h.mode + u::fmt("  %+d dB", h.snr) + (h.wpm ? u::fmt("  %d WPM", h.wpm) : ""));
            p.lines.push_back(h.src + u::fmt(", %d min ago", (int)(age / 60)) + (h.grid.empty() ? "" : "  " + h.grid));
            if (mw_->home) p.lines.push_back(fmt_dist(path_info(mw_->home->lat, mw_->home->lon, h.lat, h.lon).dist_km, units));
            pts.push_back(p);
        }
        static const char* win_name[] = {"15 minutes", "hour", "6 hours", "24 hours"};
        int wi = window_min_ <= 15 ? 0 : window_min_ <= 60 ? 1 : window_min_ <= 360 ? 2 : 3;
        Str st = u::fmt("%d station(s) heard %s in the last ", (int)pts.size(), call_.c_str()) + win_name[wi] +
                 u::fmt(" (PSKReporter %d, RBN %d).  ", psk, rbn);
        if (use_psk_) st += psk_msg_ + "  ";
        if (use_rbn_) {
            int best = 2;
            for (auto& l : rbn_) best = std::min(best, l->state.load() == 1 ? 0 : l->state.load() == 0 ? 1 : 2);
            st += best == 0 ? "RBN: connected." : best == 1 ? "RBN: connecting..." : "RBN: not reachable, retrying.";
        }
        mw_->update_points(pts, st, true);
        mw_->set_title("OpenLogBook - Who hears " + call_ + u::fmt(" (%d)", (int)pts.size()));
        if (menu_) {
            for (int i = 0; i < 4; i++) CheckMenuItem(menu_, 511 + i, MF_BYCOMMAND | (i == wi ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(menu_, 521, MF_BYCOMMAND | (use_psk_ ? MF_CHECKED : MF_UNCHECKED));
            CheckMenuItem(menu_, 522, MF_BYCOMMAND | (use_rbn_ ? MF_CHECKED : MF_UNCHECKED));
        }
    }
};
Hears* Hears::g_self = nullptr;

void Hears::gone() {
    for (auto& l : rbn_) l->stop = true;   // the threads log out and end by themselves
    rbn_.clear();
    if (g_self == this) g_self = nullptr;
    delete this;
}
void Hears::rbn_apply() {
    for (auto& l : rbn_) l->stop = true;
    rbn_.clear();
    if (!use_rbn_ || call_.empty()) return;
    Str host = u::env("HAMLOG_RBN_HOST").empty() ? Str("telnet.reversebeacon.net") : u::env("HAMLOG_RBN_HOST");
    Str ports = u::env("HAMLOG_RBN_PORTS").empty() ? Str("7000,7001") : u::env("HAMLOG_RBN_PORTS");   // CW/RTTY, FT8/FT4
    for (auto& p : u::split(ports, ',', true)) {
        int port = (int)u::to_int(u::trim(p)).value_or(0);
        if (port <= 0) continue;
        auto link = std::make_shared<RbnLink>();
        rbn_.push_back(link);
        std::thread(rbn_thread, link, app_, call_, host, port).detach();
    }
}
// "DX de KM3T-2-#:  14025.0  AD8MP  CW  23 dB  25 WPM  CQ  1802Z"
void Hears::rbn_thread(std::shared_ptr<RbnLink> link, App* app, Str call, Str host, int port) {
    static const std::regex re(R"(^DX de ([A-Z0-9/]+)[-#0-9]*:\s+([0-9.]+)\s+([A-Z0-9/]+)\s+(\S+)\s+(-?\d+) dB(?:\s+(\d+) (?:WPM|BPS))?)");
    std::map<Str, std::optional<std::tuple<double, double, bool, Str>>> where;   // skimmer -> place
    Str mine = base_call(call);
    while (!link->stop) {
        link->state = 0;
        TcpClient tc;
        Str err;
        if (!tc.connect(host, port, 15000, &err)) {
            link->state = 2;
            for (int i = 0; i < 60 && !link->stop; i++) Sleep(500);
            continue;
        }
        Str buf;
        bool logged_in = false;
        char tmp[4096];
        double last_data = u::mono_seconds();
        while (!link->stop) {
            int n = tc.recv_some(tmp, sizeof tmp, 1000);
            if (n == 0) break;                                   // closed
            if (n < 0) {                                         // nothing for a second
                if (u::mono_seconds() - last_data > 600) break;   // a quiet link for 10 minutes: reconnect
                continue;
            }
            last_data = u::mono_seconds();
            buf.append(tmp, (size_t)n);
            if (!logged_in && (u::icontains(buf, "call:") || u::icontains(buf, "callsign:") || u::icontains(buf, "login:"))) {
                tc.send_all(call + "\r\n");
                logged_in = true;
                link->state = 1;
                buf.clear();
                continue;
            }
            size_t nl;
            while ((nl = buf.find('\n')) != Str::npos) {
                Str line = u::trim(buf.substr(0, nl));
                buf.erase(0, nl + 1);
                std::smatch m;
                if (!std::regex_search(line, m, re)) continue;
                if (base_call(u::upper(m[3].str())) != mine) continue;
                Str sk = u::upper(m[1].str());
                if (!where.count(sk)) {   // where the skimmer is: the callbook / QRZ / HamQTH, else its country
                    StrVec e;
                    Row r;
                    try { r = app->lookup_now(sk, e); } catch (std::exception&) {}
                    r["call"] = sk;
                    double la, lo;
                    bool ap;
                    if (qso_location(r, app->resolver.get(), la, lo, ap)) where[sk] = std::make_tuple(la, lo, ap, u::get(r, "gridsquare"));
                    else where[sk] = std::nullopt;
                }
                if (!where[sk]) continue;
                Heard h;
                h.src = "RBN";
                h.rx = sk;
                h.mhz = u::to_double(m[2].str()).value_or(0) / 1000.0;
                h.band = freq_to_band(h.mhz);
                h.mode = m[4].str();
                h.snr = (int)u::to_int(m[5].str()).value_or(0);
                h.wpm = m[6].matched ? (int)u::to_int(m[6].str()).value_or(0) : 0;
                h.t = u::to_epoch(u::utc_now());
                std::tie(h.lat, h.lon, h.approx, h.grid) = *where[sk];
                ui::post([h, link]() { if (!link->stop && g_self) g_self->rbn_heard(h); });
            }
            if (buf.size() > 65536) buf.clear();
        }
        tc.close();
        if (!link->stop) {
            link->state = 2;
            for (int i = 0; i < 20 && !link->stop; i++) Sleep(500);
        }
    }
}
}  // namespace

void open_hears(App* app) {
    if (Hears::g_self) { Hears::g_self->raise(); return; }
    Hears::g_self = new Hears(app);
}
