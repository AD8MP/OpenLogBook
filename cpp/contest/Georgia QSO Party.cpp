// Georgia QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, gaqsoparty.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Georgia QSO Party";
    r.brief = "GAQP";
    r.id = "GA-QSO-PARTY";
    r.log = "GAQP";
    r.prefix = "gaqp_";
    r.send = "Send it through gaqsoparty.com (Log submission)";
    r.state = "GA";
    r.state_name = "Georgia";
    r.month = 4; r.week = 2;   // the second full weekend of April
    r.periods = {{18, 10}, {38, 10}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/ga_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"M2", "Multi-operator, two transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: TWO"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"ROVM", "Rover, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W on CW, 10 W on SSB", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.count_in = "SP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 0;
    r.own_state = true;
    return qsoparty_module(std::move(r));
}
