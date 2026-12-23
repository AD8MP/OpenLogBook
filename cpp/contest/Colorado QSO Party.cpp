// Colorado QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, coloradoqsoparty.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Colorado QSO Party";
    r.brief = "COQP";
    r.id = "COQP";
    r.log = "COQP";
    r.prefix = "coqp_";
    r.send = "Upload it at coqp.contesting.com";
    r.state = "CO";
    r.state_name = "Colorado";
    r.month = 9; r.week = 2;   // the second full weekend of September
    r.periods = {{14, 14}};
    r.days = 7;
    r.bands = {"80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/co_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "CSP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 1;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) { bonus_activated(v, s, out, 15, 500); };
    return qsoparty_module(std::move(r));
}
