// Maine QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, ws1sm.com/MEQP, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Maine QSO Party";
    r.brief = "MEQP";
    r.id = "ME-QSO-PARTY";
    r.log = "MEQP";
    r.prefix = "meqp_";
    r.send = "E-mail it to maineqsoparty@gmail.com";
    r.state = "ME";
    r.state_name = "Maine";
    r.month = 9; r.week = 4;   // the fourth full weekend of September
    r.periods = {{12, 24}};
    r.days = 16;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 1}};
    r.counties = {
#include "shared/counties/me_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.provinces = {{"AB", "Alberta"}, {"BC", "British Columbia"}, {"LB", "Labrador"}, {"MB", "Manitoba"}, {"NB", "New Brunswick"}, {"NF", "Newfoundland"},
                   {"NS", "Nova Scotia"}, {"NT", "Northwest Territories"}, {"NU", "Nunavut"}, {"ON", "Ontario"}, {"PE", "Prince Edward Island"},
                   {"QC", "Quebec"}, {"SK", "Saskatchewan"}, {"YT", "Yukon"}};
    r.count_in = "CSP"; r.per_in = 'X'; r.per_out = 'X';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.all_work = true;
    r.points = [](const Contact& c, const Station&, double pts) { return c.kind == 'C' ? 2 : pts; };
    return qsoparty_module(std::move(r));
}
