// South Dakota QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules, sdqsoparty.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "South Dakota QSO Party";
    r.brief = "SDQP";
    r.id = "SDQSOP";
    r.log = "SDQP";
    r.prefix = "sdqp_";
    r.send = "E-mail it to w0ej@arrl.net";
    r.state = "SD";
    r.state_name = "South Dakota";
    r.month = 10; r.week = 2;   // the second full weekend of October
    r.periods = {{18, 24}};
    r.days = 13;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "FT8", "FT4", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 1}};
    r.counties = {
#include "shared/counties/sd_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.grid_modes = {"FT8", "FT4"};
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.dc_is_md = true;
    r.part = [](const Contact& c) { return c.group == "Digital" ? Str("digital") : Str(); };   // times grid squares, by itself
    r.mults = [](const Contact& c, const Station&, StrVec& v) { if (c.group == "Digital") v.clear(); if (c.kind == 'G') v.push_back("grid:" + c.qth); };
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { bonus_stations(v, out, {"W0OJY"}, 100, ONCE); };
    return qsoparty_module(std::move(r));
}
