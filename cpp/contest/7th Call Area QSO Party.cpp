// 7th Call Area QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, 7qp.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "7th Call Area QSO Party";
    r.brief = "7QP";
    r.id = "7QP";
    r.log = "7QP";
    r.prefix = "7qp_";
    r.send = "Upload it at 7qp.contesting.com";
    r.state = "WA";
    r.state_name = "the 7th call area";
    r.month = 5; r.week = 1;   // the first full weekend of May
    r.periods = {{13, 18}};
    r.days = 12;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 4}};
    r.counties = {
#include "shared/counties/7qp_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"},
        {"EXPM", "Expedition, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: EXPEDITION"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "SP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2; r.dx_max = 10;
    r.own_state = true;
    r.dc_is_md = true;
    return qsoparty_module(std::move(r));
}
