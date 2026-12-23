// Ohio QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, ohqp.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Ohio QSO Party";
    r.brief = "OhQP";
    r.id = "MRRC-OHQP";
    r.log = "OHQP";
    r.prefix = "ohqp_";
    r.send = "Upload it at ohqp.org";
    r.state = "OH";
    r.state_name = "Ohio";
    r.month = 8; r.week = 4;   // the fourth full weekend of August
    r.periods = {{16, 12}};
    r.days = 7;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/oh_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.count_in = "CSP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 1;
    r.no_mult = {"NU", "YT"};
    return qsoparty_module(std::move(r));
}
