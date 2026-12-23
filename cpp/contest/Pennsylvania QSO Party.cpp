// Pennsylvania QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, paqso.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Pennsylvania QSO Party";
    r.brief = "PAQP";
    r.id = "PA-QSO-PARTY";
    r.log = "PAQP";
    r.prefix = "paqp_";
    r.send = "Upload it at paqso.org (Log submission)";
    r.state = "PA";
    r.state_name = "Pennsylvania";
    r.month = 10; r.week = 2;   // the second full weekend of October
    r.periods = {{16, 12}, {37, 9}};
    r.days = 7;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/pa_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"ROVM", "Rover, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"LINE", "County line station", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 2}};
    r.rst = false;
    r.serial = true;
    r.line_max = 4;
    r.states = {
        {"AB", "Alberta"}, {"AK", "Alaska"}, {"AL", "Alabama"}, {"AR", "Arkansas"},
        {"AZ", "Arizona"}, {"BC", "British Columbia"}, {"CO", "Colorado"}, {"CT", "Connecticut"},
        {"DE", "Delaware"}, {"EB", "East Bay"}, {"EMA", "Eastern Massachusetts"}, {"ENY", "Eastern New York"},
        {"EPA", "Eastern Pennsylvania"}, {"EWA", "Eastern Washington"}, {"GA", "Georgia"}, {"GH", "Golden Horseshoe"},
        {"IA", "Iowa"}, {"ID", "Idaho"}, {"IL", "Illinois"}, {"IN", "Indiana"},
        {"KS", "Kansas"}, {"KY", "Kentucky"}, {"LA", "Louisiana"}, {"LAX", "Los Angeles"},
        {"MB", "Manitoba"}, {"MDC", "Maryland - DC"}, {"ME", "Maine"}, {"MI", "Michigan"},
        {"MN", "Minnesota"}, {"MO", "Missouri"}, {"MS", "Mississippi"}, {"MT", "Montana"},
        {"NB", "New Brunswick"}, {"NC", "North Carolina"}, {"ND", "North Dakota"}, {"NE", "Nebraska"},
        {"NFL", "Northern Florida"}, {"NH", "New Hampshire"}, {"NL", "Newfoundland and Labrador"}, {"NLI", "New York City - Long Island"},
        {"NM", "New Mexico"}, {"NNJ", "Northern New Jersey"}, {"NNY", "Northern New York"}, {"NS", "Nova Scotia"},
        {"NTX", "North Texas"}, {"NV", "Nevada"}, {"OH", "Ohio"}, {"OK", "Oklahoma"},
        {"ONE", "Ontario East"}, {"ONN", "Ontario North"}, {"ONS", "Ontario South"}, {"OR", "Oregon"},
        {"ORG", "Orange"}, {"PAC", "Pacific"}, {"PE", "Prince Edward Island"}, {"PR", "Puerto Rico"},
        {"QC", "Quebec"}, {"RI", "Rhode Island"}, {"SB", "Santa Barbara"}, {"SC", "South Carolina"},
        {"SCV", "Santa Clara Valley"}, {"SD", "South Dakota"}, {"SDG", "San Diego"}, {"SF", "San Francisco"},
        {"SFL", "Southern Florida"}, {"SJV", "San Joaquin Valley"}, {"SK", "Saskatchewan"}, {"SNJ", "Southern New Jersey"},
        {"STX", "South Texas"}, {"SV", "Sacramento Valley"}, {"TER", "Northwest Territories / Nunavut"}, {"TN", "Tennessee"},
        {"UT", "Utah"}, {"VA", "Virginia"}, {"VI", "US Virgin Islands"}, {"VT", "Vermont"},
        {"WCF", "West Central Florida"}, {"WI", "Wisconsin"}, {"WMA", "Western Massachusetts"}, {"WNY", "Western New York"},
        {"WPA", "Western Pennsylvania"}, {"WTX", "West Texas"}, {"WV", "West Virginia"}, {"WWA", "Western Washington"},
        {"WY", "Wyoming"}, {"YT", "Yukon"}};
    r.with_county = {"EPA", "WPA"};
    r.count_in = "CS"; r.per_in = '1'; r.per_out = '1';
    r.dx = 1;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        bonus_stations(v, out, {"K3ZMC"}, 200, EVERY);
        if (s.category != "LINE" && s.category.substr(0, 3) != "POR") bonus_activated(v, s, out, 10, 500);
    };
    return qsoparty_module(std::move(r));
}
