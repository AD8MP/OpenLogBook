#include "clusters.h"
#include "net.h"
#include "bands.h"
#include "datasources.h"
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <memory>
#include <mutex>
#include <regex>
#include <thread>

// ---------------------------------------------------------------- the list
std::vector<ClusterNode> starter_clusters() {
    struct S { const char* name; const char* host; int port; const char* soft; const char* notes; bool skim; };
    static const S list[] = {
        {"VE7CC-1", "dxc.ve7cc.net", 7373, "CC Cluster", "Canada. One of the most used nodes; extensive filters", false},
        {"W3LPL", "w3lpl.net", 7373, "AR-Cluster", "Maryland, USA. Busy contest and DX node with CW skimmer spots", false},
        {"K1TTT", "k1ttt.net", 7373, "AR-Cluster", "Massachusetts, USA. Yankee Clipper Contest Club", false},
        {"W1NR", "dx.w1nr.net", 7300, "DXSpider", "Massachusetts, USA. Worldwide spots", false},
        {"W1NR-US", "usdx.w1nr.net", 7300, "DXSpider", "Massachusetts, USA. Only spots from North America (CQ zones 1-8)", false},
        {"N2WQ-1", "cluster.n2wq.com", 7373, "CC Cluster", "Connecticut, USA", false},
        {"N4ZKF-1", "dxc.n4zkf.com", 7373, "CC Cluster", "Florida, USA", false},
        {"W9PA", "dxc.w9pa.net", 7373, "AR-Cluster", "Indiana, USA. Includes CW skimmer spots", false},
        {"AI9T", "dxc.ai9t.com", 7300, "CC Cluster", "Illinois, USA", false},
        {"NC7J", "dxc.nc7j.com", 7373, "CC Cluster", "Utah, USA. Only automatic CW and RTTY skimmer spots", true},
        {"N7OD", "n7od.pentux.net", 7300, "DXSpider", "California, USA. Has FT8 and FT4 spots", false},
        {"G1FEF-2", "dxc.hamserve.uk", 7300, "DXSpider", "United Kingdom. Worldwide spots and the Reverse Beacon Network", false},
        {"DA0BCC-7", "dx.da0bcc.de", 7300, "DXSpider", "Germany", false},
        {"DL9GTB", "cluster.dl9gtb.de", 8000, "CC Cluster", "Germany", false},
        {"EA4URE-2", "ea4ure.com", 7300, "DXSpider", "Spain", false},
        {"9M2PJU-1", "9m2pju.hamradio.my", 7300, "DXSpider", "Malaysia", false},
    };
    std::vector<ClusterNode> v;
    for (auto& s : list) {
        ClusterNode n;
        n.name = s.name; n.host = s.host; n.port = s.port; n.software = s.soft; n.notes = s.notes; n.skimmer = s.skim;
        v.push_back(n);
    }
    return v;
}
std::vector<ClusterNode> load_clusters(const Settings& s) {
    bool ok = false;
    Json j = Json::parse(u::get(s, "dx_clusters"), &ok);
    std::vector<ClusterNode> v;
    if (ok && j.t == Json::Array) {
        for (auto& x : j.a) {
            ClusterNode n;
            n.name = x["name"].str(); n.host = x["host"].str(); n.port = (int)x["port"].num(7300);
            n.software = x["software"].str(); n.call = x["call"].str(); n.password = x["password"].str();
            n.commands = x["commands"].str(); n.notes = x["notes"].str();
            n.on = x["on"].b; n.skimmer = x["skimmer"].b;
            if (!n.name.empty() && !n.host.empty()) v.push_back(n);
        }
        return v;
    }
    v = starter_clusters();
    // the one node of earlier versions
    Str host = u::lower(u::trim(u::get(s, "cluster_host"))), pw = u::get(s, "cluster_password");
    if (!host.empty()) {
        for (auto& n : v) if (n.host == host) { n.password = pw; return v; }
        ClusterNode n;
        n.name = host; n.host = host; n.password = pw; n.software = "Other"; n.notes = "From your earlier settings";
        n.port = (int)u::to_int(u::get(s, "cluster_port", "23")).value_or(23);
        v.insert(v.begin(), n);
    }
    return v;
}
Str dump_clusters(const std::vector<ClusterNode>& v) {
    Json a = Json::array();
    for (auto& n : v) {
        Json o = Json::object();
        o["name"] = Json(n.name); o["host"] = Json(n.host); o["port"] = Json(n.port); o["software"] = Json(n.software);
        o["call"] = Json(n.call); o["password"] = Json(n.password); o["commands"] = Json(n.commands); o["notes"] = Json(n.notes);
        o["on"] = Json(n.on); o["skimmer"] = Json(n.skimmer);
        a.push(o);
    }
    return a.dump();
}
Str cluster_login(const ClusterNode& n, const Settings& s) {
    for (const Str& c : {n.call, u::get(s, "spot_call"), u::get(s, "station_callsign")}) {
        Str t = u::upper(u::trim(c));
        if (!t.empty()) return t;
    }
    return "";
}

// ---------------------------------------------------------------- reading spots
// Mode by where in the band it is; used only when the comment does not name one. "DATA" = digital, not known which.
static Str mode_by_freq(double f) {
    for (auto m : {"FT8", "FT4"}) if (spot_dial_freq(f + 1e-6, m) != f + 1e-6) return m;
    struct P { double lo, cw, data; };   // CW from lo, digital from cw, phone from data
    static const P plan[] = {{1.8, 1.838, 1.843}, {3.5, 3.57, 3.6}, {5.0, 5.0, 5.0}, {7.0, 7.04, 7.1}, {10.1, 10.13, 11},
                             {14.0, 14.07, 14.112}, {18.068, 18.095, 18.11}, {21.0, 21.07, 21.15}, {24.89, 24.915, 24.93},
                             {28.0, 28.07, 28.3}, {50.0, 50.1, 50.1}, {144.0, 144.1, 144.1}};
    const P* p = nullptr;
    for (auto& x : plan) if (f >= x.lo) p = &x;
    if (!p || f >= 148) return "";
    if (f >= 144.3) return "FM";
    return f < p->cw ? "CW" : f < p->data ? "DATA" : "SSB";
}
bool parse_cluster_line(const Str& raw, Spot& s, bool& skimmer) {
    Str line;
    for (char ch : raw) {
        unsigned char c = (unsigned char)ch;
        if (c == 7) continue;                       // bell
        line += c < 32 ? ' ' : c > 126 ? '?' : ch;
    }
    line = u::trim(line);
    if (line.size() > 200) return false;
    // DX de W3LPL-#:    14025.0  K1ABC        CW 25 dB 22 WPM CQ             1203Z FN42
    static const std::regex live(R"(^DX de ([A-Z0-9/\-]+#?)\s*:?\s*(\d+(?:\.\d+)?)\s+([A-Z0-9/]+)\s+(.*?)\s*\b(\d{2})(\d{2})Z\b(?!.*\b\d{4}Z\b).*$)",
                                 std::regex::icase);
    //  14025.0 K1ABC       16-Dec-2026 1203Z  comment                    <W3LPL>
    static const std::regex old(R"(^(\d+(?:\.\d+)?)\s+([A-Z0-9/]+)\s+(\d{1,2})-([A-Z]{3})-(\d{4})\s+(\d{2})(\d{2})Z\s*(.*?)\s*<([A-Z0-9/\-#]+)>.*$)",
                                std::regex::icase);
    std::smatch m;
    int64_t now = u::to_epoch(u::utc_now());
    s = Spot();
    double khz = 0;
    if (u::starts(u::lower(line), "dx de ")) {
        if (!std::regex_match(line, m, live)) return false;
        s.de = u::upper(m[1].str());
        khz = std::atof(m[2].str().c_str());
        s.call = u::upper(m[3].str());
        s.comment = u::trim(m[4].str());
        u::DT d = u::utc_now();
        d.hour = std::atoi(m[5].str().c_str()); d.min = std::atoi(m[6].str().c_str()); d.sec = 0;
        s.time = u::to_epoch(d);
        if (s.time > now + 600) s.time -= 86400;    // just after midnight UTC
    } else {
        if (!std::regex_match(line, m, old)) return false;
        static const Str months = "JANFEBMARAPRMAYJUNJULAUGSEPOCTNOVDEC";
        size_t mon = months.find(u::upper(m[4].str()));
        if (mon == Str::npos || mon % 3) return false;
        khz = std::atof(m[1].str().c_str());
        s.call = u::upper(m[2].str());
        u::DT d = u::utc_now();
        d.year = std::atoi(m[5].str().c_str()); d.mon = (int)mon / 3 + 1; d.day = std::atoi(m[3].str().c_str());
        d.hour = std::atoi(m[6].str().c_str()); d.min = std::atoi(m[7].str().c_str()); d.sec = 0;
        s.time = u::to_epoch(d);
        s.comment = u::trim(m[8].str());
        s.de = u::upper(m[9].str());
    }
    if (s.call.size() < 3 || s.time > now + 600) return false;
    if (s.time > now) s.time = now;
    s.mhz = khz / 1000;
    if (freq_to_band(s.mhz).empty()) return false;
    Str c = u::upper(s.comment);
    skimmer = u::contains(s.de, "#") || (u::contains(c, " DB") && (u::contains(c, "WPM") || u::contains(c, "BPS")));
    s.de = u::replace_all(u::replace_all(s.de, "-#", ""), "#", "");
    s.mode = spot_mode("", s.comment);
    if (s.mode.empty()) {
        s.guessed = true;
        s.raw_mode = mode_by_freq(s.mhz);
        if (s.raw_mode != "DATA") s.mode = s.raw_mode;
    } else s.raw_mode = s.mode;
    s.type = "DX";
    static const std::regex sota(R"(\b([A-Z0-9]{1,3}/[A-Z]{2}-\d{3})\b)"), park(R"(\b[A-Z0-9]{1,3}-\d{4,5}\b)"), qrt(R"(\bQRT\b)");
    if (u::contains(c, "POTA") && std::regex_search(c, m, park)) {
        Str ref = first_pota_park(m[0].str());
        if (!ref.empty()) { s.type = "POTA"; s.ref = ref; }
    } else if (std::regex_search(c, m, sota)) { s.type = "SOTA"; s.ref = m[1].str(); }
    s.qrt = std::regex_search(c, qrt);
    return true;
}

// ---------------------------------------------------------------- one telnet session
namespace {
using Stop = std::atomic<bool>;
struct PostReq {   // a spot to send over a connection that is already open
    Str line, call, me, reply;
    ULONGLONG until = 0;
    std::atomic<bool> done{false};
    Str result;    // read only after done
};

class Session {
public:
    TcpClient tcp;
    bool closed = false;
    bool fatal = false;   // trying again would not help until the settings change
    Str text;             // received, not yet consumed
    // Adds what arrives within ms to text, without the telnet negotiation.
    bool read(int ms) {
        char buf[4096];
        ULONGLONG t0 = GetTickCount64();
        int n = tcp.recv_some(buf, sizeof buf, ms);
        if (n == 0) { closed = true; return false; }
        if (n < 0) {      // nothing yet, or a broken connection: that returns at once, again and again
            if ((int)(GetTickCount64() - t0) < ms / 2) { if (++quick_ > 5) closed = true; Sleep(20); }
            else quick_ = 0;
            return false;
        }
        quick_ = 0;
        for (int i = 0; i < n; i++) {
            unsigned char c = (unsigned char)buf[i];
            if (iac_ == 1) { iac_ = c == 250 ? 3 : c >= 251 && c <= 254 ? 2 : 0; continue; }   // SB..., WILL/WONT/DO/DONT x
            if (iac_ == 2) { iac_ = 0; continue; }
            if (iac_ == 3) { if (c == 255) iac_ = 4; continue; }
            if (iac_ == 4) { iac_ = c == 240 ? 0 : 3; continue; }
            if (c == 255) { iac_ = 1; continue; }
            if (c) text += (char)c;
        }
        return true;
    }
    // "" = logged in
    Str login(const ClusterNode& n, const Str& call, const Stop& stop) {
        if (call.empty()) { fatal = true; return "enter your callsign in Settings > Station"; }
        Str err;
        if (!tcp.connect(n.host, n.port, 8000, &err)) return err;
        auto asks = [&](std::initializer_list<const char*> words) {
            Str t = u::lower(u::trim(text));
            for (auto w : words) if (u::ends(t, w)) return true;
            return false;
        };
        auto wait = [&](int ms, std::initializer_list<const char*> words) {
            ULONGLONG end = GetTickCount64() + ms;
            while (GetTickCount64() < end && !closed && !stop) {
                read(250);
                if (asks(words)) return true;
            }
            return false;
        };
        // the prompt differs between node programs: "login:", "Please enter your call:", ...
        if (!wait(12000, {"login:", "call:", "callsign:", "call sign:", "your callsign", "your call"}))
            return closed ? "the cluster closed the connection" : "the cluster did not ask for a callsign";
        while (read(400)) {}   // "Please enter your call:" may be followed by "login:"
        text.clear();
        if (!tcp.send_all(call + "\r\n")) return "the cluster closed the connection";
        wait(6000, {"password:", ">"});
        if (asks({"password:"})) {
            if (n.password.empty()) { fatal = true; return "the cluster asks for a password: enter it in Settings > Spotting"; }
            text.clear();
            if (!tcp.send_all(n.password + "\r\n")) return "the cluster closed the connection";
            wait(6000, {"password:", "login:", ">"});
            Str t = u::lower(text);
            bool no = u::contains(t, "wrong") || u::contains(t, "invalid") || u::contains(t, "incorrect") || u::contains(t, "sorry");
            if (asks({"password:", "login:"}) || (no && (closed || u::contains(t, "password")))) {
                fatal = true;
                return "the cluster did not accept the password";
            }
        }
        Str t = u::lower(text);
        if (asks({"login:", "call:"}) || (closed && (u::contains(t, "invalid") || u::contains(t, "not valid") || u::contains(t, "sorry")))) {
            fatal = true;
            return "the cluster did not accept " + call;
        }
        return closed ? "the cluster closed the connection" : "";
    }
private:
    int iac_ = 0, quick_ = 0;
};

const char* NO_ECHO = "sent, but the cluster did not show the spot back - check a spot list in a few minutes";
// What the node said to a DX line. Other stations' spots keep coming in between, so only lines about this one count.
// "" = shown back, "?" = no answer yet
Str judge(const Str& reply, const Str& call, const Str& login) {
    Str me = u::lower(login.substr(0, login.find('-')));
    for (auto& raw : u::split(u::replace_all(reply, "\r", "\n"), '\n', true)) {
        Str l = u::trim(raw), low = u::lower(l);
        if (u::starts(low, "dx de ")) {
            if (u::starts(low, "dx de " + me) && u::contains(low, u::lower(call))) return "";
            continue;
        }
        for (auto w : {"error", "invalid", "not allowed", "not permitted", "sorry", "unknown command", "no spot", "rejected", "not registered"})
            if (u::contains(low, w)) return "the cluster answered: " + l.substr(0, 160);
    }
    return "?";
}

struct Conn {
    ClusterNode node;
    Str login, sig;
    Stop stop{false}, up{false};
    std::mutex mx;                 // state, out
    Str state = "Connecting...";
    std::deque<std::shared_ptr<PostReq>> out;
    void say(const Str& s) { std::lock_guard<std::mutex> g(mx); state = s; }
};
struct Hub {
    std::mutex mx;                 // taken before a Conn's
    std::map<Str, std::shared_ptr<Conn>> conns;
    int users = 0;
    ULONGLONG idle = 0;
    std::deque<std::pair<uint64_t, Spot>> spots;
    uint64_t seq = 0;
};
Hub& hub() { static Hub* h = new Hub; return *h; }   // never destroyed: threads may outlive main()

// True when this connection should end. No spot list on screen for 5 seconds also ends it; changing the layout,
// which closes the list and opens it again, does not.
bool over(const std::shared_ptr<Conn>& c) {
    if (c->stop) return true;
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    if (h.users > 0 || GetTickCount64() - h.idle < 5000) return false;
    auto it = h.conns.find(c->node.name);
    if (it != h.conns.end() && it->second == c) h.conns.erase(it);
    c->stop = true;
    return true;
}
void add_spot(const Spot& s) {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    h.spots.emplace_back(++h.seq, s);
    while (h.spots.size() > 5000) h.spots.pop_front();
}
void finish(const std::shared_ptr<PostReq>& r, const Str& result) { r->result = result; r->done = true; }

// Logged in: read spots, and send what the Spot window hands over, until the connection ends.
void pump(const std::shared_ptr<Conn>& c, Session& s, long long& count) {
    const ClusterNode& n = c->node;
    StrVec cmds;
    if (n.software != "Other") cmds.push_back(n.skimmer ? "set/skimmer" : n.software == "DXSpider" ? "unset/skimmer" : "set/noskimmer");
    for (auto& x : u::split(n.commands, ';', true)) if (!u::trim(x).empty()) cmds.push_back(u::trim(x));
    cmds.push_back("sh/dx");   // the latest spots, so the list does not start empty
    for (auto& x : cmds) { s.tcp.send_all(x + "\r\n"); Sleep(200); }
    ULONGLONG heard = GetTickCount64(), poked = heard;
    std::shared_ptr<PostReq> post;
    while (!s.closed && !over(c)) {
        c->say("Connected - " + u::commas(count) + (count == 1 ? " spot" : " spots"));
        if (s.read(500)) heard = poked = GetTickCount64();
        size_t from = 0, at;
        while ((at = s.text.find_first_of("\r\n", from)) != Str::npos) {
            Str line = s.text.substr(from, at - from);
            from = at + 1;
            if (line.empty()) continue;
            if (post) post->reply += line + "\n";
            Spot sp;
            bool skim = false;
            if (!parse_cluster_line(line, sp, skim) || (skim && !n.skimmer)) continue;
            sp.via = n.name;
            add_spot(sp);
            count++;
        }
        s.text.erase(0, from);
        if (s.text.size() > 4000) s.text.clear();
        ULONGLONG now = GetTickCount64();
        if (post) {
            Str r = judge(post->reply, post->call, post->me);
            if (r != "?" || now > post->until) { finish(post, r == "?" ? Str(NO_ECHO) : r); post = nullptr; }
        } else {
            { std::lock_guard<std::mutex> g(c->mx); if (!c->out.empty()) { post = c->out.front(); c->out.pop_front(); } }
            if (post) {
                post->until = now + 6000;
                if (!s.tcp.send_all(post->line + "\r\n")) { finish(post, "the cluster closed the connection"); post = nullptr; s.closed = true; }
            }
        }
        if (now - poked > 240000) { poked = now; if (!s.tcp.send_all("\r\n")) s.closed = true; }   // keeps routers from dropping it
        if (now - heard > 1200000) s.closed = true;
    }
    if (post) finish(post, NO_ECHO);
}
void run_conn(std::shared_ptr<Conn> c) {
    int fails = 0;
    long long count = 0;
    while (!over(c)) {
        c->say("Connecting...");
        Session s;
        Str err = s.login(c->node, c->login, c->stop);
        if (err.empty()) {
            ULONGLONG t0 = GetTickCount64();
            c->up = true;
            pump(c, s, count);
            std::deque<std::shared_ptr<PostReq>> left;
            { std::lock_guard<std::mutex> g(c->mx); c->up = false; left.swap(c->out); }
            for (auto& r : left) finish(r, "the cluster closed the connection");
            if (!s.closed) { s.tcp.send_all("bye\r\n"); return; }
            if (GetTickCount64() - t0 > 120000) fails = 0;   // thrown out at once, over and over, is a failure too
            err = "the cluster closed the connection";
        }
        if (c->stop) return;
        err[0] = (char)toupper((unsigned char)err[0]);
        int wait = std::min(600, 30 << std::min(fails, 5));   // 30 s, 1, 2, 4, 8, then every 10 minutes
        fails++;
        c->say(err + (s.fatal ? Str() : " - trying again in " + (wait < 60 ? std::to_string(wait) + " s" : std::to_string(wait / 60) + " min")));
        s.tcp.close();
        for (ULONGLONG end = GetTickCount64() + wait * 1000ULL; s.fatal || GetTickCount64() < end; Sleep(250)) if (over(c)) return;
    }
}
// The open connection to this node under this callsign, if any: a second login would end the first.
std::shared_ptr<Conn> live_conn(const ClusterNode& n, const Str& login) {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    for (auto& [k, c] : h.conns)
        if (c->up && !c->stop && u::lower(c->node.host) == u::lower(n.host) && c->node.port == n.port && c->login == login) return c;
    return nullptr;
}
}  // namespace

void clusters_apply(const Settings& st) {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    if (h.users <= 0) return;
    std::map<Str, std::shared_ptr<Conn>> keep;
    for (auto& n : load_clusters(st)) {
        if (!n.on || keep.count(n.name)) continue;
        Str login = cluster_login(n, st);
        Str sig = u::join({n.host, std::to_string(n.port), n.software, login, n.password, n.commands, n.skimmer ? "1" : "0"}, "\n");
        auto it = h.conns.find(n.name);
        if (it != h.conns.end() && it->second->sig == sig && !it->second->stop) { keep[n.name] = it->second; continue; }
        if (it != h.conns.end()) it->second->stop = true;
        auto c = std::make_shared<Conn>();
        c->node = n; c->login = login; c->sig = sig;
        keep[n.name] = c;
        std::thread(run_conn, c).detach();
    }
    for (auto& [k, c] : h.conns) if (!keep.count(k)) c->stop = true;
    h.conns.swap(keep);
}
void clusters_run(bool on, const Settings& st) {
    {
        Hub& h = hub();
        std::lock_guard<std::mutex> g(h.mx);
        h.users += on ? 1 : -1;
        if (!on) { h.idle = GetTickCount64(); return; }
    }
    clusters_apply(st);
}
bool clusters_running() { Hub& h = hub(); std::lock_guard<std::mutex> g(h.mx); return h.users > 0; }
std::map<Str, Str> clusters_state() {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    std::map<Str, Str> r;
    for (auto& [k, c] : h.conns) { std::lock_guard<std::mutex> g2(c->mx); r[k] = c->state; }
    return r;
}
void clusters_count(int& connected, int& on) {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    connected = 0;
    on = (int)h.conns.size();
    for (auto& [k, c] : h.conns) if (c->up) connected++;
}
std::vector<Spot> clusters_new(uint64_t& since) {
    Hub& h = hub();
    std::lock_guard<std::mutex> g(h.mx);
    std::vector<Spot> v;
    for (auto it = h.spots.rbegin(); it != h.spots.rend() && it->first > since; ++it) v.push_back(it->second);
    std::reverse(v.begin(), v.end());
    since = h.seq;
    return v;
}
Str cluster_post(const ClusterNode& n, const Str& login, const Str& khz, const Str& call, const Str& text) {
    Str line = "DX " + khz + " " + call + (text.empty() ? "" : " " + text);
    if (auto c = live_conn(n, login)) {
        auto r = std::make_shared<PostReq>();
        r->line = line; r->call = call; r->me = login;
        bool queued = false;
        { std::lock_guard<std::mutex> g(c->mx); if (c->up) { c->out.push_back(r); queued = true; } }
        if (queued) {
            for (int i = 0; i < 150 && !r->done; i++) Sleep(100);
            return r->done ? r->result : Str(NO_ECHO);
        }
    }
    Session s;
    Stop stop{false};
    Str err = s.login(n, login, stop);
    if (!err.empty()) return err;
    s.text.clear();
    if (!s.tcp.send_all(line + "\r\n")) return "the cluster closed the connection";
    Str r = "?";
    for (ULONGLONG end = GetTickCount64() + 6000; r == "?" && GetTickCount64() < end && !s.closed;) {
        s.read(300);
        r = judge(s.text.substr(0, s.text.find_last_of("\r\n") + 1), call, login);   // whole lines only
    }
    s.tcp.send_all("bye\r\n");
    return r == "?" ? Str(NO_ECHO) : r;
}
Str cluster_test(const ClusterNode& n, const Str& login) {
    if (live_conn(n, login)) return "";
    Session s;
    Stop stop{false};
    Str err = s.login(n, login, stop);
    if (err.empty()) s.tcp.send_all("bye\r\n");
    return err;
}
