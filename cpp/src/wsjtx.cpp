#include <winsock2.h>
#include <ws2tcpip.h>
#include "wsjtx.h"
#include "adif.h"
#include "bands.h"
#include "ui.h"
#include <atomic>
#include <mutex>
#include <thread>

namespace wsjtx {
namespace {
const uint32_t MAGIC = 0xadbccbda;

// Qt QDataStream, big-endian
struct Reader {
    const Str& d;
    size_t p = 0;
    bool ok = true;
    explicit Reader(const Str& s) : d(s) {}
    uint64_t be(int n) {
        if (p + n > d.size()) { ok = false; p = d.size(); return 0; }
        uint64_t v = 0;
        for (int i = 0; i < n; i++) v = (v << 8) | (unsigned char)d[p++];
        return v;
    }
    uint32_t u32() { return (uint32_t)be(4); }
    int32_t i32() { return (int32_t)be(4); }
    uint64_t u64() { return be(8); }
    int64_t i64() { return (int64_t)be(8); }
    bool b() { return be(1) != 0; }
    Str s() {   // utf8 QByteArray: length, then bytes; 0xffffffff = null
        uint32_t n = u32();
        if (!ok || n == 0xffffffff) return "";
        if (p + n > d.size()) { ok = false; p = d.size(); return ""; }
        Str v = d.substr(p, n);
        p += n;
        return v;
    }
    // QDateTime: Julian day, ms since midnight, time spec (2 = offset from UTC, followed by the offset)
    int64_t dt() {
        int64_t jd = i64();
        uint32_t ms = u32();
        uint8_t spec = (uint8_t)be(1);
        int32_t off = spec == 2 ? i32() : 0;
        if (!ok || jd <= 0) return 0;
        return (jd - 2440588) * 86400 + ms / 1000 - off;   // 2440588 = 1970-01-01
    }
};

struct State {
    std::mutex m;
    std::atomic<int> gen{0};
    uintptr_t sock = ~(uintptr_t)0;
    Str last;
} g;

bool wsa() {
    static bool ok = [] { WSADATA w; return WSAStartup(MAKEWORD(2, 2), &w) == 0; }();
    return ok;
}

void listen_thread(SOCKET s, int gen, Hooks h) {
    char buf[8192];
    while (g.gen == gen) {
        int n = recv(s, buf, sizeof buf, 0);
        if (g.gen != gen) break;
        if (n <= 0) continue;   // timeout: look at gen again
        int type = 0;
        Status st;
        Row q;
        Str app;
        if (!parse(Str(buf, (size_t)n), type, st, q, app)) continue;
        { std::lock_guard<std::mutex> l(g.m); g.last = app; }
        if (type == 1 && h.status) ui::post([h, st, gen]() { if (g.gen == gen) h.status(st); });
        if ((type == 5 || type == 12) && h.logged && !q.empty()) ui::post([h, q, app, gen]() { if (g.gen == gen) h.logged(q, app); });
    }
    closesocket(s);
}
}  // namespace

bool parse(const Str& data, int& type, Status& st, Row& q, Str& app) {
    Reader r(data);
    if (r.u32() != MAGIC) return false;
    uint32_t schema = r.u32();
    type = (int)r.u32();
    app = r.s();
    if (!r.ok || schema < 2) return false;
    st.app = app;
    if (type == 1) {
        st.dial_mhz = (double)r.u64() / 1e6;
        st.mode = r.s();
        st.dx_call = u::upper(u::trim(r.s()));
        r.s();                 // report
        r.s();                 // tx mode
        r.b();                 // tx enabled
        st.transmitting = r.b();
        r.b();                 // decoding
        r.u32(); r.u32();      // rx / tx audio offsets
        st.de_call = r.s();
        r.s();                 // de grid
        st.dx_grid = u::trim(r.s());
        return r.ok || !st.mode.empty();
    }
    if (type == 12) {          // Logged ADIF: the contact as an ADIF record
        Str adif = r.s();
        if (!r.ok) return false;
        auto recs = parse_adif(adif.find("<EOH>") == Str::npos && adif.find("<eoh>") == Str::npos ? "<eoh>" + adif : adif);
        if (recs.empty()) return false;
        q = record_to_qso(recs[0]);
        return !u::get(q, "call").empty();
    }
    if (type == 5) {           // QSO logged
        int64_t off = r.dt();
        Str call = u::upper(u::trim(r.s())), grid = u::trim(r.s());
        uint64_t hz = r.u64();
        Str mode = r.s(), sent = r.s(), rcvd = r.s(), pwr = r.s(), comment = r.s(), name = r.s();
        int64_t on = r.dt();
        Str op = r.s(), mycall = r.s(), mygrid = r.s(), xs = r.s(), xr = r.s(), prop = r.s();
        if (call.empty() || !on) return false;
        auto day = [](int64_t t) { return u::strftime_dt(u::from_epoch(t), "%Y%m%d"); };
        auto hms = [](int64_t t) { return u::strftime_dt(u::from_epoch(t), "%H%M%S"); };
        ModePair mp = mode_to_adif(mode);
        Str mhz = u::fmt("%.6f", (double)hz / 1e6);
        q = {{"call", call}, {"gridsquare", grid}, {"freq", mhz}, {"band", freq_to_band(mhz)}, {"mode", mp.mode.empty() ? mode : mp.mode},
             {"submode", mp.submode}, {"rst_sent", sent}, {"rst_rcvd", rcvd}, {"tx_pwr", pwr}, {"comment", comment}, {"name", name},
             {"qso_date", day(on)}, {"time_on", hms(on)}, {"qso_date_off", day(off ? off : on)}, {"time_off", hms(off ? off : on)},
             {"operator", op}, {"station_callsign", mycall}, {"my_gridsquare", mygrid}, {"stx_string", xs}, {"srx_string", xr},
             {"prop_mode", prop}};
        for (auto it = q.begin(); it != q.end();) it = it->second.empty() ? q.erase(it) : std::next(it);
        return true;
    }
    return true;   // heartbeat, decode, ...: known, nothing to do
}

void start(const Str& addr, int port, Hooks h) {
    stop();
    int gen = ++g.gen;
    if (!wsa()) { if (h.state) h.state("Winsock is not available"); return; }
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    BOOL yes = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof yes);   // other programs may share a multicast group
    DWORD tmo = 500;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tmo, sizeof tmo);
    in_addr group{};
    bool multicast = inet_pton(AF_INET, addr.c_str(), &group) == 1 && (ntohl(group.s_addr) >> 28) == 14;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (!multicast && addr == "127.0.0.1") inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    if (s == INVALID_SOCKET || bind(s, (sockaddr*)&a, sizeof a) != 0) {
        int e = WSAGetLastError();
        if (s != INVALID_SOCKET) closesocket(s);
        if (h.state)
            h.state(e == WSAEADDRINUSE ? u::fmt("UDP port %d is in use by another program (JTAlert or GridTracker?). "
                                                "Use a multicast address in that program and here, or another port.", port)
                                       : u::fmt("cannot listen on UDP port %d (error %d)", port, e));
        return;
    }
    if (multicast) {
        ip_mreq mr{};
        mr.imr_multiaddr = group;
        mr.imr_interface.s_addr = htonl(INADDR_ANY);
        setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mr, sizeof mr);
        // also on the loopback interface, where WSJT-X on the same computer usually sends
        inet_pton(AF_INET, "127.0.0.1", &mr.imr_interface);
        setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char*)&mr, sizeof mr);
    }
    { std::lock_guard<std::mutex> l(g.m); g.sock = (uintptr_t)s; g.last.clear(); }
    std::thread(listen_thread, s, gen, h).detach();
    if (h.state) h.state("");
}
void stop() {
    ++g.gen;   // the thread closes its socket within half a second
    std::lock_guard<std::mutex> l(g.m);
    g.sock = ~(uintptr_t)0;
}
bool running() {
    std::lock_guard<std::mutex> l(g.m);
    return g.sock != ~(uintptr_t)0;
}
Str last_heard() {
    std::lock_guard<std::mutex> l(g.m);
    return g.last;
}
}  // namespace wsjtx
