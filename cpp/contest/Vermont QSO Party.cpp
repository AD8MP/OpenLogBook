// Vermont QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules, vtqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Vermont QSO Party";
    r.brief = "VTQP";
    r.id = "VT-QSO-PARTY";
    r.log = "VTQP";
    r.prefix = "vtqp_";
    r.send = "Upload it at vtqp.contesting.com";
    r.state = "VT";
    r.state_name = "Vermont";
    r.month = 2; r.week = 1;   // the first full weekend of February
    r.periods = {{0, 48}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "FT8", "FT4", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 3}, {"RTTY", {"RTTY"}, 2}, {"Digital", {"FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 2}};
    r.counties = {
#include "shared/counties/vt_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1.5}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 2}};
    r.line_max = 4;
    r.grid_modes = {"FT8", "FT4"}; r.grids_out = {"FN32", "FN33", "FN34", "FN35", "FN44"};
    r.count_in = "CSP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.points = [](const Contact& c, const Station& s, double pts) { return !s.inside && is_station(c.call, "W1AW/1") ? pts + 2 : pts; };
    r.mults = [](const Contact& c, const Station& s, StrVec& v) {
        if (c.group == "Digital") v.clear();                              // only grid squares count there
        if (c.kind == 'G' && !s.inside) v.push_back("grid:" + c.qth + "|");
        if (is_station(c.call, "W1NVT")) v.push_back("club station:W1NVT");
    };
    r.more_mults = [](const Contacts& v, const Station& s, Extras& out) {
        std::set<Str> grids;
        for (auto& c : v) if (s.inside && c.kind == 'G') grids.insert(c.qth);
        if (grids.size() >= 3) out.push_back({std::to_string(grids.size()) + " grid squares, divided by 3", (double)(grids.size() / 3)});
    };
    return qsoparty_module(std::move(r));
}
