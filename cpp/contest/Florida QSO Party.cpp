// Florida QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, fqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Florida QSO Party";
    r.brief = "FQP";
    r.id = "FCG-FQP";
    r.log = "FLQP";
    r.prefix = "flqp_";
    r.send = "Upload it at fqp.contesting.com";
    r.state = "FL";
    r.state_name = "Florida";
    r.month = 4; r.week = -2;   // the last full weekend of April
    r.periods = {{16, 10}, {36, 10}};
    r.days = 10;
    r.bands = {"40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/fl_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 3}};
    r.line_max = 2;
    r.others = {{"R1", "maritime mobile, region 1"}, {"R2", "maritime mobile, region 2"}, {"R3", "maritime mobile, region 3"}};
    r.count_in = "SPR"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 2;
    r.own_state = true;
    return qsoparty_module(std::move(r));
}
