// North Carolina QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules, ncqsoparty.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "North Carolina QSO Party";
    r.brief = "NCQP";
    r.id = "NC-QSO-PARTY";
    r.log = "NCQP";
    r.prefix = "ncqp_";
    r.send = "Upload it at ncqsoparty.org/logs";
    r.state = "NC";
    r.state_name = "North Carolina";
    r.month = 2; r.week = -2;   // the last full weekend of February, on Sunday
    r.periods = {{39, 10}};
    r.days = 8;
    r.bands = {"80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 5}};
    r.counties = {
#include "shared/counties/nc_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W on CW and digital, 10 W on phone", "CATEGORY-POWER: QRP", 1}};
    r.rst = false;
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 1;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        bonus_stations(v, out, {"N4H", "N4I", "N4K", "N4E", "N4N", "N4C"}, 50, ONCE);
        if (out.size() == 6) out.push_back({"all six bonus stations", 200});
        bonus_activated(v, s, out, 1, 100);
    };
    return qsoparty_module(std::move(r));
}
