#include "cat.h"
#include "net.h"
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <cmath>
#include <algorithm>

const std::vector<int> BAUD_RATES = {1200, 4800, 9600, 19200, 38400, 57600, 115200};

const RadioDef* radio_by_name(const Str& name) {
    for (auto& r : RADIOS) if (r.name == name) return &r;
    return nullptr;
}

std::vector<std::pair<Str, Str>> list_ports() {
    std::vector<std::pair<Str, Str>> out;
    HDEVINFO h = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (h != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA d{}; d.cbSize = sizeof d;
        for (DWORD i = 0; SetupDiEnumDeviceInfo(h, i, &d); i++) {
            wchar_t name[256] = {0};
            HKEY k = SetupDiOpenDevRegKey(h, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
            if (k == INVALID_HANDLE_VALUE) continue;
            DWORD sz = sizeof name, type = 0;
            LONG r = RegQueryValueExW(k, L"PortName", nullptr, &type, (LPBYTE)name, &sz);
            RegCloseKey(k);
            if (r != ERROR_SUCCESS || wcsncmp(name, L"COM", 3) != 0) continue;
            wchar_t fr[512] = {0};
            SetupDiGetDeviceRegistryPropertyW(h, &d, SPDRP_FRIENDLYNAME, nullptr, (PBYTE)fr, sizeof fr, nullptr);
            out.push_back({u::N(name), u::N(fr)});
        }
        SetupDiDestroyDeviceInfoList(h);
    }
    if (out.empty()) {   // fall back to the registry list
        HKEY k;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &k) == ERROR_SUCCESS) {
            wchar_t vn[256], vd[256];
            for (DWORD i = 0;; i++) {
                DWORD nl = 256, dl = sizeof vd, type;
                if (RegEnumValueW(k, i, vn, &nl, nullptr, &type, (LPBYTE)vd, &dl) != ERROR_SUCCESS) break;
                out.push_back({u::N(vd), u::N(vn)});
            }
            RegCloseKey(k);
        }
    }
    std::sort(out.begin(), out.end(), [](auto& a, auto& b) {
        auto na = u::to_int(a.first.substr(3)), nb = u::to_int(b.first.substr(3));
        if (na && nb) return *na < *nb;
        return a.first < b.first;
    });
    return out;
}

// ---------- serial port ----------
namespace {
class SerialPort : public Port {
public:
    HANDLE h = INVALID_HANDLE_VALUE;
    ~SerialPort() override { close(); }
    int read(uint8_t* buf, int n, int timeout_ms) override {
        COMMTIMEOUTS t{};
        t.ReadIntervalTimeout = MAXDWORD; t.ReadTotalTimeoutMultiplier = MAXDWORD;
        t.ReadTotalTimeoutConstant = (DWORD)std::max(1, timeout_ms);
        t.WriteTotalTimeoutConstant = 1000;
        SetCommTimeouts(h, &t);
        DWORD got = 0;
        if (!ReadFile(h, buf, n, &got, nullptr)) throw CatError(u::fmt("Serial read failed (error %lu)", GetLastError()));
        return (int)got;
    }
    void write(const Str& data) override {
        DWORD put = 0;
        if (!WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) || put != data.size())
            throw CatError(u::fmt("Serial write failed (error %lu)", GetLastError()));
    }
    void flush_input() override { PurgeComm(h, PURGE_RXCLEAR); }
    void close() override { if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); h = INVALID_HANDLE_VALUE; } }
};
}  // namespace

std::unique_ptr<Port> open_serial(const Str& port, int baud, int stopbits, bool dtr, bool rts) {
    if (port.empty()) throw CatError("No serial port selected");
    auto sp = std::make_unique<SerialPort>();
    std::wstring path = L"\\\\.\\" + u::W(port);
    sp->h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (sp->h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        throw CatError("Cannot open " + port + ": " + (e == ERROR_ACCESS_DENIED ? Str("port is in use by another program")
                       : e == ERROR_FILE_NOT_FOUND ? Str("port not found") : u::fmt("error %lu", e)));
    }
    DCB d{}; d.DCBlength = sizeof d;
    GetCommState(sp->h, &d);
    d.BaudRate = baud; d.ByteSize = 8; d.Parity = NOPARITY;
    d.StopBits = stopbits == 2 ? TWOSTOPBITS : ONESTOPBIT;
    d.fBinary = TRUE; d.fParity = FALSE;
    d.fOutxCtsFlow = FALSE; d.fOutxDsrFlow = FALSE; d.fOutX = FALSE; d.fInX = FALSE;
    // keep DTR/RTS low by default so PTT/CW keying lines aren't asserted
    d.fDtrControl = dtr ? DTR_CONTROL_ENABLE : DTR_CONTROL_DISABLE;
    d.fRtsControl = rts ? RTS_CONTROL_ENABLE : RTS_CONTROL_DISABLE;
    d.fDsrSensitivity = FALSE; d.fAbortOnError = FALSE;
    if (!SetCommState(sp->h, &d)) throw CatError(u::fmt("Cannot configure %s (error %lu)", port.c_str(), GetLastError()));
    EscapeCommFunction(sp->h, dtr ? SETDTR : CLRDTR);
    EscapeCommFunction(sp->h, rts ? SETRTS : CLRRTS);
    PurgeComm(sp->h, PURGE_RXCLEAR | PURGE_TXCLEAR);
    return sp;
}

// ---------- helpers ----------
int64_t bcd_to_int(const uint8_t* data, size_t n, bool le) {
    int64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = le ? data[n - 1 - i] : data[i];
        v = v * 100 + ((b >> 4) & 0xF) * 10 + (b & 0xF);
    }
    return v;
}
std::vector<uint8_t> int_to_bcd(int64_t value, int nbytes, bool le) {
    Str s = std::to_string(value < 0 ? -value : value);
    while ((int)s.size() < nbytes * 2) s = "0" + s;
    s = s.substr(s.size() - nbytes * 2);
    std::vector<uint8_t> out;
    for (int i = 0; i < nbytes * 2; i += 2) out.push_back((uint8_t)(((s[i] - '0') << 4) | (s[i + 1] - '0')));
    if (le) std::reverse(out.begin(), out.end());
    return out;
}
Str default_sideband(double mhz) { return (mhz < 10 && !(mhz > 5.0 && mhz < 5.5)) ? "LSB" : "USB"; }
static double now() { return u::mono_seconds(); }

// ---------- SerialRig ----------
SerialRig::SerialRig(std::unique_ptr<Port> p, const SerialOpts& o) : port_(std::move(p)) {
    max_power_ = o.max_power ? o.max_power : 100;
    want_power_ = o.read_power;
}
RigReading SerialRig::read() { std::lock_guard<std::mutex> g(lock_); return do_read(); }
void SerialRig::set_freq(double mhz) { std::lock_guard<std::mutex> g(lock_); do_set_freq(mhz); }
void SerialRig::set_mode(const Str& m, double mhz) { std::lock_guard<std::mutex> g(lock_); do_set_mode(u::upper(m), mhz); }
void SerialRig::close() { if (port_) port_->close(); }

// ---------- Icom CI-V ----------
static const std::map<int, Str> ICOM_MODES = {
    {0x00, "LSB"}, {0x01, "USB"}, {0x02, "AM"}, {0x03, "CW"}, {0x04, "RTTY"}, {0x05, "FM"}, {0x06, "WFM"},
    {0x07, "CW-R"}, {0x08, "RTTY-R"}, {0x11, "S-AM"}, {0x12, "PSK"}, {0x13, "PSK-R"}, {0x17, "DV"}, {0x22, "DD"}};
static const int CTRL = 0xE0;
using Table = std::vector<std::pair<double, double>>;
static const Table PO_TABLE = {{0, 0.0}, {143, 50.0}, {213, 100.0}, {255, 120.0}};
static const Table SWR_TABLE = {{0, 1.0}, {48, 1.5}, {80, 2.0}, {120, 3.0}, {255, 6.0}};
static double interp(double v, const Table& t) {
    for (size_t i = 0; i + 1 < t.size(); i++) {
        auto [r0, v0] = t[i]; auto [r1, v1] = t[i + 1];
        if (v <= r1) return r1 != r0 ? v0 + (v1 - v0) * (v - r0) / (r1 - r0) : v1;
    }
    auto [r0, v0] = t[t.size() - 2]; auto [r1, v1] = t[t.size() - 1];
    return v1 + (v1 - v0) * (v - r1) / (r1 - r0);
}
static int level(const std::vector<uint8_t>& fr, size_t start) { return (int)bcd_to_int(&fr[start], 2, false); }
static double round1(double v) { return std::round(v * 10) / 10; }

IcomRig::IcomRig(std::unique_ptr<Port> p, const Str& civ, const SerialOpts& o) : SerialRig(std::move(p), o) {
    protocol = "icom";
    addr = (int)strtol(civ.empty() ? "94" : civ.c_str(), nullptr, 16);
}
std::optional<std::vector<uint8_t>> IcomRig::read_frame(double deadline) {
    std::vector<uint8_t> buf;
    while (now() < deadline) {
        uint8_t b;
        int ms = (int)std::max(1.0, (deadline - now()) * 1000);
        if (port_->read(&b, 1, std::min(ms, 50)) <= 0) continue;
        buf.push_back(b);
        if (b == 0xFD) {
            for (int i = (int)buf.size() - 2; i >= 0; i--) {
                if (buf[i] == 0xFE && buf[i + 1] == 0xFE) {   // the last FE FE pair
                    return std::vector<uint8_t>(buf.begin() + i, buf.end());
                }
            }
            buf.clear();
        }
    }
    return std::nullopt;
}
std::optional<std::vector<uint8_t>> IcomRig::transact(const std::vector<uint8_t>& payload, double timeout, int a, bool any_source) {
    int to_addr = a < 0 ? addr : a;
    try { port_->flush_input(); } catch (...) {}
    Str frame = {(char)0xFE, (char)0xFE, (char)to_addr, (char)CTRL};
    for (auto b : payload) frame += (char)b;
    frame += (char)0xFD;
    port_->write(frame);
    double deadline = now() + timeout;
    for (;;) {
        auto fr = read_frame(deadline);
        if (!fr) return std::nullopt;
        auto& f = *fr;
        if (f.size() < 6) continue;
        int to = f[2], frm = f[3], cmd = f[4];
        if (frm == CTRL) continue;           // our own echo
        if (to != CTRL) continue;            // transceive broadcast or traffic for others
        if (!any_source && frm != to_addr) continue;
        if (cmd == 0xFA) throw CatError("Radio rejected command (NG)");
        if (cmd == 0xFB) return fr;
        if (cmd == payload[0]) {
            if (payload.size() > 1 && (payload[0] == 0x14 || payload[0] == 0x15 || payload[0] == 0x1A || payload[0] == 0x1C) &&
                (f.size() < 7 || f[5] != payload[1]))
                continue;
            return fr;
        }
    }
}
std::optional<std::vector<uint8_t>> IcomRig::optional_cmd(const Str& key, const std::vector<uint8_t>& payload, size_t min_len) {
    if (fails_[key] >= 5) return std::nullopt;
    std::optional<std::vector<uint8_t>> fr;
    try { fr = transact(payload, 0.35); } catch (CatError&) { fr.reset(); }
    if (!fr || fr->size() < min_len) { fails_[key]++; return std::nullopt; }
    fails_[key] = 0;
    return fr;
}
Meters IcomRig::read_meters() {
    Meters m;
    auto tx = optional_cmd("tx", {0x1C, 0x00}, 8);
    if (tx) { m.has_tx = true; m.tx = (*tx)[6] == 0x01; }
    if (m.tx) {
        auto po = optional_cmd("po", {0x15, 0x11}, 9);
        if (po) {
            double pct = std::max(0.0, interp(level(*po, 6), PO_TABLE));
            m.po_w = round1(pct / 100 * max_power_);
            m.po_pct = (int)std::lround(pct);
        }
        auto swr = optional_cmd("swr", {0x15, 0x12}, 9);
        if (swr) m.swr = round1(interp(level(*swr, 6), SWR_TABLE));
    } else {
        auto sm = optional_cmd("smeter", {0x15, 0x02}, 9);
        if (sm) {
            int raw = level(*sm, 6);
            m.s_raw = raw;
            if (raw <= 120) m.s_text = u::fmt("S%d", (int)std::lround(raw / 120.0 * 9));
            else m.s_text = u::fmt("S9+%ddB", (int)std::lround((raw - 120) / 121.0 * 60));
        }
    }
    return m;
}
RigReading IcomRig::do_read() {
    auto fr = transact({0x03});
    if (!fr || fr->size() < 11) throw CatError("No reply from radio (check port, baud and CI-V address)");
    RigReading r;
    r.mhz = bcd_to_int(&(*fr)[5], 5) / 1e6;
    auto fm = transact({0x04});
    if (fm && fm->size() >= 7) {
        auto it = ICOM_MODES.find((*fm)[5]);
        r.mode = it != ICOM_MODES.end() ? it->second : u::fmt("0x%02X", (*fm)[5]);
        if ((r.mode == "USB" || r.mode == "LSB" || r.mode == "FM" || r.mode == "AM") && data_supported_) {
            try {
                auto dm = transact({0x1A, 0x06}, 0.35);
                if (dm && dm->size() >= 8 && ((*dm)[6] == 1 || (*dm)[6] == 2 || (*dm)[6] == 3)) r.mode += "-D";
            } catch (CatError&) { data_supported_ = false; }
        }
    }
    if (want_power_) {
        auto pw = optional_cmd("rfpower", {0x14, 0x0A}, 9);
        if (pw) r.power = (int)std::lround(level(*pw, 6) / 255.0 * max_power_);
    }
    if (want_meters) r.meters = read_meters();
    if (r.power) r.meters.pwr_set = r.power;
    return r;
}
void IcomRig::do_set_freq(double mhz) {
    std::vector<uint8_t> p = {0x05};
    auto b = int_to_bcd(std::llround(mhz * 1e6), 5);
    p.insert(p.end(), b.begin(), b.end());
    transact(p);
}
void IcomRig::do_set_mode(const Str& mode, double mhz) {
    bool data = false;
    int m;
    if (mode == "SSB") m = default_sideband(mhz ? mhz : 14) == "LSB" ? 0x00 : 0x01;
    else if (mode == "USB") m = 0x01;
    else if (mode == "LSB") m = 0x00;
    else if (mode == "CW") m = 0x03;
    else if (mode == "AM") m = 0x02;
    else if (mode == "FM") m = 0x05;
    else if (mode == "RTTY") m = 0x04;
    else if (mode == "DSTAR") m = 0x17;
    else { m = 0x01; data = true; }   // digital modes -> USB + DATA
    transact({0x06, (uint8_t)m});
    if (data_supported_ && (m == 0x00 || m == 0x01 || m == 0x05)) {
        try { transact({0x1A, 0x06, (uint8_t)(data ? 1 : 0), (uint8_t)(data ? 1 : 0)}, 0.35); } catch (CatError&) {}
    }
}
int IcomRig::detect_address(const std::vector<int>& candidates) {
    try {
        auto fr = transact({0x03}, 0.5, 0x00, true);
        if (fr && (*fr)[3] != 0x00 && (*fr)[3] != CTRL) return (*fr)[3];
    } catch (CatError&) {}
    for (int a : candidates) {
        try {
            if (transact({0x03}, 0.2, a)) return a;
        } catch (CatError&) { return a; }   // it answered (NG) so it is listening at that address
    }
    return -1;
}

// ---------- ASCII CAT ----------
std::optional<Str> AsciiRig::cmd(const Str& text, const char* expect, double timeout) {
    try { port_->flush_input(); } catch (...) {}
    port_->write(text);
    if (!expect) return std::nullopt;
    Str buf;
    double deadline = now() + timeout;
    while (now() < deadline) {
        uint8_t b;
        if (port_->read(&b, 1, 50) <= 0) continue;
        buf += (char)b;
        if (b == ';') {
            Str s = u::trim(buf);
            if (u::starts(s, expect)) return s.substr(0, s.size() - 1);
            if (u::ends(s, "?;")) return std::nullopt;
            buf.clear();
        }
    }
    return std::nullopt;
}
static const std::map<char, Str> KENWOOD_MODES = {{'1', "LSB"}, {'2', "USB"}, {'3', "CW"}, {'4', "FM"}, {'5', "AM"},
                                                  {'6', "RTTY"}, {'7', "CW-R"}, {'8', ""}, {'9', "RTTY-R"}};
RigReading KenwoodRig::do_read() {
    auto r = cmd("FA;", "FA");
    if (!r || !u::is_digits(u::trim(r->substr(2)))) throw CatError("No reply from radio (check port and baud rate)");
    RigReading out;
    out.mhz = std::stoll(r->substr(2)) / 1e6;
    auto m = cmd("MD;", "MD");
    if (m && m->size() >= 3) {
        char code = (*m)[2];
        auto it = KENWOOD_MODES.find(code);
        out.mode = it != KENWOOD_MODES.end() ? it->second : "";
        if (code == '6' && elecraft_data()) out.mode = "DATA";
        else if ((out.mode == "USB" || out.mode == "LSB" || out.mode == "FM" || out.mode == "AM") && da_supported_) {
            auto d = cmd("DA;", "DA", 0.3);
            if (!d) da_supported_ = false;
            else if (u::ends(*d, "1")) out.mode += "-D";
        }
    }
    if (want_power_) {
        auto p = cmd("PC;", "PC", 0.3);
        if (p && p->size() >= 5 && u::is_digits(p->substr(2, 3))) out.power = std::stoi(p->substr(2, 3));
    }
    return out;
}
bool KenwoodRig::elecraft_data() {
    auto d = cmd("DT;", "DT", 0.25);
    return d && d->size() >= 3 && ((*d)[2] == '0' || (*d)[2] == '1' || (*d)[2] == '3');
}
void KenwoodRig::do_set_freq(double mhz) { cmd(u::fmt("FA%011lld;", std::llround(mhz * 1e6))); }
void KenwoodRig::do_set_mode(const Str& mode, double mhz) {
    bool data = false;
    Str code;
    if (mode == "SSB") code = default_sideband(mhz ? mhz : 14) == "LSB" ? "1" : "2";
    else {
        static const std::map<Str, Str> m = {{"USB", "2"}, {"LSB", "1"}, {"CW", "3"}, {"FM", "4"}, {"AM", "5"}, {"RTTY", "6"}};
        auto it = m.find(mode);
        if (it == m.end()) { code = "2"; data = true; } else code = it->second;
    }
    cmd("MD" + code + ";");
    if (da_supported_ && (code == "1" || code == "2" || code == "4" || code == "5")) cmd(Str("DA") + (data ? "1" : "0") + ";");
}
static const std::map<char, Str> YAESU_MODES = {
    {'1', "LSB"}, {'2', "USB"}, {'3', "CW"}, {'4', "FM"}, {'5', "AM"}, {'6', "RTTY"}, {'7', "CW-R"}, {'8', "LSB-D"},
    {'9', "RTTY-R"}, {'A', "FM-D"}, {'B', "FM"}, {'C', "USB-D"}, {'D', "AM"}, {'E', "C4FM"}, {'F', "FM-D"}};
RigReading YaesuRig::do_read() {
    auto r = cmd("FA;", "FA");
    if (!r || !u::is_digits(u::trim(r->substr(2)))) throw CatError("No reply from radio (check port, CAT RATE and stop bits)");
    digits_ = (int)r->size() - 2;
    RigReading out;
    out.mhz = std::stoll(r->substr(2)) / 1e6;
    auto m = cmd("MD0;", "MD");
    if (m && m->size() >= 4) {
        auto it = YAESU_MODES.find((*m)[3]);
        out.mode = it != YAESU_MODES.end() ? it->second : "";
    }
    if (want_power_) {
        auto p = cmd("PC;", "PC", 0.3);
        if (p && u::is_digits(p->substr(2))) out.power = std::stoi(p->substr(2));
    }
    return out;
}
void YaesuRig::do_set_freq(double mhz) { cmd(u::fmt("FA%0*lld;", digits_, std::llround(mhz * 1e6))); }
void YaesuRig::do_set_mode(const Str& mode, double mhz) {
    Str code;
    if (mode == "SSB") code = default_sideband(mhz ? mhz : 14) == "LSB" ? "1" : "2";
    else {
        static const std::map<Str, Str> m = {{"USB", "2"}, {"LSB", "1"}, {"CW", "3"}, {"FM", "4"}, {"AM", "5"}, {"RTTY", "6"}, {"C4FM", "E"}};
        auto it = m.find(mode);
        code = it == m.end() ? "C" : it->second;
    }
    cmd("MD0" + code + ";");
}
static const std::map<int, Str> YAESU5_MODES = {{0x00, "LSB"}, {0x01, "USB"}, {0x02, "CW"}, {0x03, "CW-R"}, {0x04, "AM"},
                                                {0x06, "WFM"}, {0x08, "FM"}, {0x0A, "DIG"}, {0x0C, "PKT"}, {0x82, "CW"},
                                                {0x83, "CW-R"}, {0x88, "FM"}};
Str Yaesu5Rig::send(const std::vector<uint8_t>& b, size_t reply_len) {
    try { port_->flush_input(); } catch (...) {}
    port_->write(Str(b.begin(), b.end()));
    Str data;
    if (!reply_len) return data;
    double deadline = now() + 0.6;
    while (data.size() < reply_len && now() < deadline) {
        uint8_t buf[16];
        int n = port_->read(buf, (int)std::min<size_t>(16, reply_len - data.size()), 50);
        if (n > 0) data.append((char*)buf, n);
    }
    return data;
}
RigReading Yaesu5Rig::do_read() {
    Str r = send({0, 0, 0, 0, 0x03}, 5);
    if (r.size() < 5) throw CatError("No reply from radio (check port and CAT RATE; 2 stop bits)");
    RigReading out;
    out.mhz = bcd_to_int((const uint8_t*)r.data(), 4, false) * 10 / 1e6;
    auto it = YAESU5_MODES.find((uint8_t)r[4]);
    out.mode = it != YAESU5_MODES.end() ? it->second : "";
    return out;
}
void Yaesu5Rig::do_set_freq(double mhz) {
    auto b = int_to_bcd(std::llround(mhz * 1e5), 4, false);
    b.push_back(0x01);
    send(b, 0);
}
void Yaesu5Rig::do_set_mode(const Str& mode, double mhz) {
    int m;
    if (mode == "SSB") m = default_sideband(mhz ? mhz : 14) == "LSB" ? 0x00 : 0x01;
    else {
        static const std::map<Str, int> t = {{"USB", 0x01}, {"LSB", 0x00}, {"CW", 0x02}, {"AM", 0x04}, {"FM", 0x08}};
        auto it = t.find(mode);
        m = it == t.end() ? 0x0A : it->second;
    }
    send({(uint8_t)m, 0, 0, 0, 0x07}, 0);
}

// Mode name for the network rigs: SSB becomes the band's sideband, digital modes become `data`.
static Str net_mode(const Str& mode0, double mhz, const Str& data) {
    Str m = u::upper(mode0);
    if (m == "SSB") return default_sideband(mhz ? mhz : 14);
    static const std::set<Str> same = {"USB", "LSB", "CW", "AM", "FM", "RTTY"};
    return same.count(m) ? m : data;
}

// ---------- flrig (XML-RPC) ----------
Str FlrigRig::call(const Str& method, const Str& params) {
    Str body = "<?xml version=\"1.0\"?><methodCall><methodName>" + method + "</methodName><params>" + params + "</params></methodCall>";
    auto r = http_request("POST", url_, body, {"Content-Type: text/xml"}, 2000);
    if (!r.ok()) throw CatError("flrig: " + (r.error.empty() ? Str("no reply") : r.error));
    if (u::contains(r.body, "<fault>")) throw CatError("flrig: fault reply to " + method);
    // first <value>...</value>, possibly wrapped in a type tag
    size_t a = r.body.find("<value>");
    if (a == Str::npos) return "";
    a += 7;
    size_t b = r.body.find("</value>", a);
    Str v = r.body.substr(a, b == Str::npos ? Str::npos : b - a);
    if (!v.empty() && v[0] == '<') {
        size_t gt = v.find('>');
        size_t lt = v.find('<', gt);
        v = gt == Str::npos ? "" : v.substr(gt + 1, lt == Str::npos ? Str::npos : lt - gt - 1);
    }
    return u::xml_unescape(u::trim(v));
}
RigReading FlrigRig::read() {
    RigReading r;
    auto hz = u::to_double(call("rig.get_vfo"));
    if (!hz) throw CatError("flrig: bad frequency reply");
    r.mhz = *hz / 1e6;
    r.mode = call("rig.get_mode");
    return r;
}
void FlrigRig::set_freq(double mhz) {
    call("rig.set_frequency", u::fmt("<param><value><double>%.1f</double></value></param>", mhz * 1e6));
}
void FlrigRig::set_mode(const Str& mode, double mhz) {
    Str m = net_mode(mode, mhz, "");   // flrig's names for data modes differ from radio to radio: left to the operator
    if (!m.empty()) call("rig.set_mode", "<param><value><string>" + m + "</string></value></param>");
}

// ---------- rigctld ----------
class RigctldRig : public Rig {
public:
    RigctldRig(const Str& host, int port) : host_(host), port_(port ? port : 4532) {}
    ~RigctldRig() override { close(); }
    RigReading read() override {
        auto f = cmd("f");
        auto m = cmd("m");
        RigReading r;
        auto hz = f.empty() ? std::nullopt : u::to_double(f[0]);
        if (!hz) throw CatError("rigctld: bad frequency reply");
        r.mhz = *hz / 1e6;
        r.mode = m.empty() ? "" : u::trim(m[0]);
        return r;
    }
    void set_freq(double mhz) override { cmd(u::fmt("F %lld", std::llround(mhz * 1e6))); }
    void set_mode(const Str& mode, double mhz) override { cmd("M " + net_mode(mode, mhz, "PKTUSB") + " 0"); }
    void close() override { sock_.close(); }
private:
    StrVec cmd(const Str& c) {
        Str err;
        if (!sock_.is_open() && !sock_.connect(host_, port_, 2000, &err)) throw CatError("rigctld: " + err);
        if (!sock_.send_all(c + "\n")) { close(); throw CatError("rigctld: send failed"); }
        Str data;
        size_t need = c == "m" ? 2 : 1;
        for (;;) {
            char buf[1024];
            int n = sock_.recv_some(buf, sizeof buf, 2000);
            if (n < 0) { close(); throw CatError("rigctld: no reply"); }
            if (n == 0) break;
            data.append(buf, n);
            if ((size_t)std::count(data.begin(), data.end(), '\n') >= need) break;
        }
        return u::split(data, '\n');
    }
    Str host_; int port_;
    TcpClient sock_;
};

std::unique_ptr<Rig> make_net_rig(const Str& kind, const Str& host, const Str& port) {
    int p = (int)u::to_int(port).value_or(0);
    if (kind == "flrig") return std::make_unique<FlrigRig>(host.empty() ? "127.0.0.1" : host, p ? p : 12345);
    if (kind == "rigctld") return std::make_unique<RigctldRig>(host.empty() ? "127.0.0.1" : host, p ? p : 4532);
    return nullptr;
}

std::unique_ptr<Rig> make_cat_rig(const std::map<Str, Str>& s, std::unique_ptr<Port> injected) {
    auto get = [&](const char* k, const Str& d = "") { auto it = s.find(k); return it == s.end() ? d : it->second; };
    const RadioDef* info = radio_by_name(get("cat_model"));
    Str proto = info ? info->protocol : get("cat_protocol", "icom");
    if (proto != "icom" && proto != "kenwood" && proto != "yaesu" && proto != "yaesu5") throw CatError("Unknown protocol " + proto);
    SerialOpts o;
    o.stopbits = (int)u::to_int(get("cat_stopbits")).value_or(info ? info->stopbits : 1);
    o.dtr = get("cat_dtr") == "1";
    o.rts = get("cat_rts") == "1";
    int mp = (int)u::to_int(get("cat_max_power")).value_or(0);
    o.max_power = mp ? mp : (info ? info->max_power : 100);
    o.read_power = get("cat_read_pwr", "1") != "0";
    int baud = (int)u::to_int(get("cat_baud")).value_or(info ? info->baud : 9600);
    Str port = u::split(u::trim(get("cat_port")) + " ", ' ')[0];   // "COM5  (USB Serial Device)" -> "COM5"
    std::unique_ptr<Port> p = injected ? std::move(injected) : open_serial(port, baud, o.stopbits, o.dtr, o.rts);
    if (proto == "icom") {
        Str civ = get("cat_civ");
        auto rig = std::make_unique<IcomRig>(std::move(p), civ.empty() ? (info ? info->civ : "94") : civ, o);
        rig->want_meters = get("cat_meters", "1") != "0";
        return rig;
    }
    if (proto == "kenwood") return std::make_unique<KenwoodRig>(std::move(p), o);
    if (proto == "yaesu") return std::make_unique<YaesuRig>(std::move(p), o);
    return std::make_unique<Yaesu5Rig>(std::move(p), o);
}
