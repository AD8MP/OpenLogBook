// New York QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, nyqp.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "New York QSO Party";
    r.brief = "NYQP";
    r.id = "NY-QSO-PARTY";
    r.log = "NYQP";
    r.prefix = "nyqp_";
    r.send = "Upload it at nyqp.contesting.com";
    r.state = "NY";
    r.state_name = "New York";
    r.month = 10; r.week = 3;   // the third full weekend of October
    r.periods = {{14, 12}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 3}};
    r.counties = {
#include "shared/counties/ny_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 0;
    r.own_state = true;
    r.dc_is_md = true;
    r.county_location = true;
    return qsoparty_module(std::move(r));
}
