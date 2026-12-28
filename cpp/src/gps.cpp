#include "gps.h"
#include "cat.h"
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
#include <cmath>

Str gps_port() {
    if (Str test = u::env("HAMLOG_GPS_PORT"); !test.empty()) return test == "none" ? Str() : test;   // tests: a made-up GPS
    Str out;
    HDEVINFO h = SetupDiGetClassDevsW(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) return out;
    SP_DEVINFO_DATA d{}; d.cbSize = sizeof d;
    for (DWORD i = 0; out.empty() && SetupDiEnumDeviceInfo(h, i, &d); i++) {
        wchar_t id[512] = {0}, name[512] = {0}, port[64] = {0};
        SetupDiGetDeviceRegistryPropertyW(h, &d, SPDRP_HARDWAREID, nullptr, (PBYTE)id, sizeof id - sizeof(wchar_t), nullptr);
        SetupDiGetDeviceRegistryPropertyW(h, &d, SPDRP_FRIENDLYNAME, nullptr, (PBYTE)name, sizeof name - sizeof(wchar_t), nullptr);
        const Str hw = u::upper(u::N(id)), nm = u::upper(u::N(name));
        const bool ublox = u::contains(hw, "VID_1546&PID_01A");   // u-blox receivers: 01A4 to 01A9 by generation
        if (!ublox && !u::contains(nm, "GPS") && !u::contains(nm, "GNSS") && !u::contains(nm, "U-BLOX")) continue;
        HKEY k = SetupDiOpenDevRegKey(h, &d, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (k == INVALID_HANDLE_VALUE) continue;
        DWORD sz = sizeof port - sizeof(wchar_t), type = 0;
        if (RegQueryValueExW(k, L"PortName", nullptr, &type, (LPBYTE)port, &sz) == ERROR_SUCCESS && !wcsncmp(port, L"COM", 3)) out = u::N(port);
        RegCloseKey(k);
    }
    SetupDiDestroyDeviceInfoList(h);
    return out;
}

// $GPGGA,time,4142.8989,N,07243.6347,W,quality,satellites,... *checksum. GN, GL and so on in place of GP for other systems.
static std::optional<double> degrees(const Str& v, const Str& side, const char* sides, double limit) {
    auto x = u::to_double(v);
    if (!x || *x < 0 || side.size() != 1 || (side[0] != sides[0] && side[0] != sides[1])) return std::nullopt;
    const double whole = std::floor(*x / 100), minutes = *x - whole * 100, deg = whole + minutes / 60;
    if (minutes >= 60 || deg > limit) return std::nullopt;
    return side[0] == sides[1] ? -deg : deg;
}
static bool sound(const Str& s) {   // a whole line with the right checksum
    const size_t star = s.rfind('*');
    if (s.empty() || s[0] != '$' || star == Str::npos || star + 3 > s.size()) return false;
    int sum = 0;
    for (size_t i = 1; i < star; i++) sum ^= (unsigned char)s[i];
    return u::upper(s.substr(star + 1, 2)) == u::fmt("%02X", sum);
}
bool parse_gga(const Str& line, GpsFix& out) {
    const Str s = u::trim(line);
    if (!sound(s)) return false;
    auto f = u::split(s.substr(0, s.rfind('*')), ',');
    if (f.size() < 8 || f[0].size() != 6 || f[0].substr(3) != "GGA") return false;
    const int quality = (int)u::to_int(f[6]).value_or(0);
    if (quality < 1 || quality > 5) return false;   // 0: none yet, 6: only reckoned, 7 and 8: typed in or simulated
    auto lat = degrees(f[2], f[3], "NS", 90), lon = degrees(f[4], f[5], "EW", 180);
    if (!lat || !lon || (*lat == 0 && *lon == 0)) return false;
    out = {*lat, *lon, (int)u::to_int(f[7]).value_or(0)};
    return true;
}

GpsFix read_gps(const Str& name, const std::function<bool()>& cancelled) {
    auto port = open_serial(name, 9600, 1, true, true);
    const double t0 = u::mono_seconds();
    double first = 0, lat = 0, lon = 0, base = 0;
    int n = 0;
    bool talks = false;
    GpsFix last;
    Str buf;
    while (!cancelled()) {
        const double now = u::mono_seconds();
        if (n && (n >= 5 || now - first > 6)) break;
        if (!n && now - t0 > (talks ? 45 : 8)) {
            port->close();
            throw CatError(talks ? "The GPS has no position yet. It needs a clear view of the sky, and can take a few minutes after it was off. Then try again."
                                 : "The GPS on " + name + " sends nothing that OpenLogBook can read.");
        }
        uint8_t b[256];
        const int got = port->read(b, sizeof b, 200);
        if (got > 0) buf.append((const char*)b, got);
        for (size_t e; (e = buf.find('\n')) != Str::npos; buf.erase(0, e + 1)) {
            const Str line = u::trim(buf.substr(0, e));
            if (sound(line)) talks = true;
            if (!parse_gga(line, last)) continue;
            if (!n++) { first = u::mono_seconds(); base = last.lon; }
            lat += last.lat;
            lon += last.lon - base > 180 ? last.lon - 360 : last.lon - base < -180 ? last.lon + 360 : last.lon;   // on both sides of the date line
        }
        if (buf.size() > 4096) buf.clear();
    }
    port->close();
    if (!n) throw CatError("Stopped.");
    lat /= n; lon /= n;
    return {lat, lon > 180 ? lon - 360 : lon < -180 ? lon + 360 : lon, last.satellites};
}
