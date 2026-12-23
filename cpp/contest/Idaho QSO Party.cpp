// Idaho QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, idqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Idaho QSO Party";
    r.brief = "IDQP";
    r.id = "ID-QSO-PARTY";
    r.log = "IDQP";
    r.prefix = "idqp_";
    r.send = "Upload it at idqp.contesting.com";
    r.state = "ID";
    r.state_name = "Idaho";
    r.month = 3; r.week = 2;   // the second full weekend of March
    r.periods = {{16, 12}, {38, 12}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/id_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.rst = false;
    r.line_max = 4;
    r.count_in = "SP"; r.per_in = 'M'; r.per_out = 'M';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.points = [](const Contact&, const Station& s, double pts) { return s.power == 'Q' ? 5 : pts; };
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { bonus_stations(v, out, {"K7S", "K7P", "K7U", "K7D"}, 5, ONCE); };
    return qsoparty_module(std::move(r));
}
