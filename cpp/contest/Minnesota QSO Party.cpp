// Minnesota QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules, mnqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Minnesota QSO Party";
    r.brief = "MNQP";
    r.id = "MN-QSO-PARTY";
    r.log = "MNQP";
    r.prefix = "mnqp_";
    r.send = "Upload it at mnqp.contesting.com";
    r.state = "MN";
    r.state_name = "Minnesota";
    r.month = 2; r.week = 1;   // the first full weekend of February
    r.periods = {{14, 10}};
    r.days = 6;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}};
    r.counties = {
#include "shared/counties/mn_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.rst = false;
    r.name = true;
    r.line_max = 2;
    r.count_in = "SP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 1;
    r.own_state = true;
    return qsoparty_module(std::move(r));
}
