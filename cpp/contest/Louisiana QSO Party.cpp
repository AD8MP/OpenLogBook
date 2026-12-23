// Louisiana QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, laqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Louisiana QSO Party";
    r.brief = "LAQP";
    r.id = "LA-QSO-PARTY";
    r.log = "LAQP";
    r.prefix = "laqp_";
    r.send = "Upload it at laqp.contesting.com";
    r.state = "LA";
    r.state_name = "Louisiana";
    r.unit = "parish"; r.units = "parishes";
    r.month = 4; r.week = 1;   // the first full weekend of April
    r.periods = {{14, 12}};
    r.days = 10;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW/Digital", {"CW", "RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 4}};
    r.counties = {
#include "shared/counties/la_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"ROVM", "Rover, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.count_in = "CSP"; r.per_in = 'X'; r.per_out = 'X';
    r.dx = 2;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        bonus_stations(v, out, {"N5LCC"}, 100, ONCE);
        bonus_activated(v, s, out, 1, 50);
    };
    return qsoparty_module(std::move(r));
}
