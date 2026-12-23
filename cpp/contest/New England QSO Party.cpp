// New England QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, neqp.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "New England QSO Party";
    r.brief = "NEQP";
    r.id = "NEQP";
    r.log = "NEQP";
    r.prefix = "neqp_";
    r.send = "Upload it at neqp.contesting.com";
    r.state = "MA";
    r.state_name = "New England";
    r.month = 5; r.week = 1;   // the first full weekend of May
    r.periods = {{20, 9}, {37, 11}};
    r.days = 30;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW/Digital", {"CW", "RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/neqp_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.provinces = {{"AB", "Alberta"}, {"BC", "British Columbia"}, {"LB", "Labrador"}, {"MB", "Manitoba"}, {"NB", "New Brunswick"}, {"NF", "Newfoundland"},
                   {"NS", "Nova Scotia"}, {"NT", "Northwest Territories"}, {"NU", "Nunavut"}, {"ON", "Ontario"}, {"PE", "Prince Edward Island"},
                   {"QC", "Quebec"}, {"SK", "Saskatchewan"}, {"YT", "Yukon"}};
    r.count_in = "SP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    return qsoparty_module(std::move(r));
}
