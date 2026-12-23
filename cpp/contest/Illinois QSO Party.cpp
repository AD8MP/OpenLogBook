// Illinois QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, w9awe.org (ILQP), read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Illinois QSO Party";
    r.brief = "ILQP";
    r.id = "IL-QSO-PARTY";
    r.log = "ILQP";
    r.prefix = "ilqp_";
    r.send = "E-mail it to n9jf@arrl.net";
    r.state = "IL";
    r.state_name = "Illinois";
    r.month = 10; r.week = 3;   // the third full weekend of October, on Sunday
    r.periods = {{41, 8}};
    r.days = 18;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW/Digital", {"CW", "RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/il_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"UNL", "Unlimited (several transmitters)", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W on CW and digital, 10 W on phone", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2; r.dx_max = 5;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { bonus_stations(v, out, {"W9AWE", "W9OAB"}, 100, ONCE); };
    return qsoparty_module(std::move(r));
}
