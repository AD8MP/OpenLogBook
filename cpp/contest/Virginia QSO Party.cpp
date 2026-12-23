// Virginia QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, qsl.net/sterling, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Virginia QSO Party";
    r.brief = "VAQP";
    r.id = "VA-QSO-PARTY";
    r.log = "VAQP";
    r.prefix = "vaqp_";
    r.send = "Send it through the party's web page (qsl.net/sterling)";
    r.state = "VA";
    r.state_name = "Virginia";
    r.unit = "county or city"; r.units = "counties and cities";
    r.month = 3; r.week = 3;   // the third full weekend of March
    r.periods = {{14, 14}, {36, 12}};
    r.days = 25;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FT4", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 2}};
    r.counties = {
#include "shared/counties/va_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"ROV", "Rover, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"ROVM", "Rover, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"},
        {"EXPM", "Expedition, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: EXPEDITION"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.rst = false;
    r.serial = true;
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.dc_is_md = true;
    r.points = [](const Contact& c, const Station&, double pts) { return c.kind == 'C' && on_the_move(c.call) ? 3 : pts; };
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) { bonus_activated(v, s, out, 1, 100); };
    return qsoparty_module(std::move(r));
}
