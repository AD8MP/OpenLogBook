// New Jersey QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, sites.google.com/view/k2td-bcrc/nj-qp, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "New Jersey QSO Party";
    r.brief = "NJQP";
    r.id = "NJQP";
    r.log = "NJQP";
    r.prefix = "njqp_";
    r.send = "E-mail it to NewJerseyQSOParty@gmail.com";
    r.state = "NJ";
    r.state_name = "New Jersey";
    r.month = 9; r.week = 2;   // the second full weekend of September
    r.periods = {{14, 12}};
    r.days = 19;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/nj_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 4}};
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 1;
    r.dc_is_md = true;
    return qsoparty_module(std::move(r));
}
