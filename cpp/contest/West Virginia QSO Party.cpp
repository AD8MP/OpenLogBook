// West Virginia QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, qsl.net/wvqp, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "West Virginia QSO Party";
    r.brief = "WVQP";
    r.id = "WVQP";
    r.log = "WVQP";
    r.prefix = "wvqp_";
    r.send = "E-mail it to wvqplogs@gmail.com";
    r.state = "WV";
    r.state_name = "West Virginia";
    r.month = 6; r.week = 3;   // the third full weekend of June
    r.periods = {{16, 12}};
    r.days = 18;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/wv_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W on CW, 10 W on voice", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        bonus_stations(v, out, {"W8WVA"}, 100, PER_BAND_MODE);
        bonus_activated(v, s, out, 1, 100);
    };
    return qsoparty_module(std::move(r));
}
