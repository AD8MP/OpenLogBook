// Wisconsin QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, warac.org/wqp/wqp.htm, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Wisconsin QSO Party";
    r.brief = "WIQP";
    r.id = "WI-QSO-PARTY";
    r.log = "WIQP";
    r.prefix = "wiqp_";
    r.send = "E-mail it to wiqp-logs@warac.org";
    r.state = "WI";
    r.state_name = "Wisconsin";
    r.month = 3; r.week = 2;   // the second full weekend of March, on Sunday
    r.periods = {{42, 7}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/wi_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROOK", "Single operator, rookie", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE|CATEGORY-OVERLAY: ROOKIE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1.5}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 2}};
    r.rst = false;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 0;
    r.own_state = true;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        Contacts hf;
        for (auto& c : v) if (c.band != "6m" && c.band != "2m" && c.band != "1.25m" && c.band != "70cm") hf.push_back(c);
        bonus_stations(hf, out, {"W9FK"}, 100, PER_BAND_MODE);
        bonus_activated(v, s, out, 12, 500);
    };
    return qsoparty_module(std::move(r));
}
