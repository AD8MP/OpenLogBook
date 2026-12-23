// Indiana QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, hdxcc.org/inqp, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Indiana QSO Party";
    r.brief = "INQP";
    r.id = "IN-QSO-PARTY";
    r.log = "INQP";
    r.prefix = "inqp_";
    r.send = "E-mail it to inqplogs@fastmail.com";
    r.state = "IN";
    r.state_name = "Indiana";
    r.month = 5; r.week = 1;   // the first full weekend of May
    r.periods = {{15, 12}};
    r.days = 30;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/in_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"PORM", "Portable, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.short_code = "IN";
    r.count_in = "CSP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 0;
    r.dc_is_md = true;
    return qsoparty_module(std::move(r));
}
