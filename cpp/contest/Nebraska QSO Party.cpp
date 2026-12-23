// Nebraska QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, nebraskaqsoparty.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Nebraska QSO Party";
    r.brief = "NEBQP";
    r.id = "NE-QSO-PARTY";
    r.log = "NEBQP";
    r.prefix = "nebqp_";
    r.send = "E-mail it to nebraskaqsoparty@gmail.com";
    r.state = "NE";
    r.state_name = "Nebraska";
    r.month = 4; r.week = -2;   // the last full weekend of April
    r.periods = {{13, 36}};
    r.days = 11;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 1}, {"FT8", {"FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 1}};
    r.counties = {
#include "shared/counties/ne_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - 100 W or more", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - less than 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 5}};
    r.rst = false;
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) {
        bonus_stations(v, out, {"KA0BOJ"}, 100, ONCE);
        bonus_stations(v, out, {"K0SMM", "K0RPT", "K0NEB", "NF0N", "N0FER", "KE0XQ"}, 50, ONCE);
    };
    return qsoparty_module(std::move(r));
}
