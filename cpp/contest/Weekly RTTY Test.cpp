// WRT, the Weekly RTTY Test, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// Rules of radiosport.world/wrt.html, and the organizers' WRT.udc 1.0.2 for the names used in the log file
#include "shared/qsoparty.h"

namespace {
Str from_call(const Str& call) {
    const Str n = u::get(host::country(call), "dxcc");
    if (n.empty() || n == "1" || n == "291") return "";   // ask: any state or province
    return n == "6" ? "AK" : n == "110" ? "HI" : "DX";
}
Str by_band(const Contacts& v) {
    std::map<Str, int> n;
    for (auto& c : v) n[c.band]++;
    Str o = "For 3830scores.com, contacts by band:\n";
    for (auto b : {"80m", "40m", "20m", "15m", "10m"}) o += "    " + Str(b) + ": " + std::to_string(n[b]) + "\n";
    return o;
}
}  // namespace

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Weekly RTTY Test";
    r.brief = "WRT";
    r.id = "WRT";
    r.log = "WRT";
    r.prefix = "wrt_";
    r.send = "Report your score at 3830scores.com";
    r.state_name = "the US or Canada";
    r.unit = "state or province"; r.units = "states and provinces";
    r.weekly = 20240105;            // the first: a Friday in UTC
    r.periods = {{1.75, 0.5}};      // 0145Z to 0215Z
    r.days = 0;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.modes = {"RTTY"};
    r.groups = {{"RTTY", {"RTTY"}, 1}};
    r.regions = true;
    r.counties = state_list();
    for (auto& p : province_list()) r.counties.push_back(p);
    r.from_call = from_call;
    r.prefix_sent = true;
    r.also = {{"NF", "NL"}, {"LB", "NL"}, {"PEI", "PE"}, {"NWT", "NT"}, {"PQ", "QC"}, {"ONT", "ON"}};
    r.qth_text = "their state or province (for example OH), or DX for a station in another country, which sends its prefix";
    r.rst = false; r.name = true;
    r.once = true;
    r.all_work = true;
    r.count_in = ""; r.per_in = '1'; r.per_out = '1';
    r.dx = 0;
    r.mults = [](const Contact& c, const Station&, StrVec& v) { v = {"call:" + c.call}; };   // each callsign, once
    r.special = "Different callsigns";
    r.note = by_band;
    r.categories = {{"SO", "Single operator", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE"}};
    r.powers = {{'L', "Low - up to 100 W", "LOW"}, {'Q', "QRP - up to 5 W", "QRP"}};
    r.header = [](const Station& s, const Str&) {
        return StrVec{"CATEGORY-OPERATOR: SINGLE-OP", "CATEGORY-TRANSMITTER: ONE", Str("CATEGORY-POWER: ") + (s.power == 'Q' ? "QRP" : "LOW"),
                      "CATEGORY-BAND: ALL", "CATEGORY-MODE: RTTY"};
    };
    return qsoparty_module(std::move(r));
}
