// Kansas QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, ksqsoparty.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Kansas QSO Party";
    r.brief = "KSQP";
    r.id = "KS-QSO-PARTY";
    r.log = "KSQP";
    r.prefix = "ksqp_";
    r.send = "Upload it at ksqp.contesting.com";
    r.state = "KS";
    r.state_name = "Kansas";
    r.month = 8; r.week = -2;   // the last full weekend of August
    r.periods = {{14, 12}, {38, 6}};
    r.days = 32;
    r.bands = {"80m", "40m", "20m", "15m", "10m", "6m"};
    r.modes = {"SSB", "CW", "RTTY", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"RTTY", {"RTTY"}, 3}};
    r.counties = {
#include "shared/counties/ks_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"YOUTH", "Youth", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE|CATEGORY-OVERLAY: YOUTH"},
        {"CLUB", "Club", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "SP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 1;
    r.own_state = true;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { bonus_stations(v, out, {"KS0KS"}, 100, ONCE); };
    return qsoparty_module(std::move(r));
}
