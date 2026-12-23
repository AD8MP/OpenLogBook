// South Carolina QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// February 2026 rules, scqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "South Carolina QSO Party";
    r.brief = "SCQP";
    r.id = "SC-QSO-PARTY";
    r.log = "SCQP";
    r.prefix = "scqp_";
    r.send = "Upload it at scqp.contesting.com";
    r.state = "SC";
    r.state_name = "South Carolina";
    r.month = 2; r.week = -1;   // the last Saturday of February
    r.periods = {{15, 11}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FT4", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 2}};
    r.counties = {
#include "shared/counties/sc_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = 'X'; r.per_out = 'X';
    r.dx = 0;
    r.own_state = true;
    r.points = [](const Contact& c, const Station& s, double pts) { return s.inside && c.kind != 'C' ? 4 : pts; };
    r.mults = [](const Contact& c, const Station& s, StrVec& v) {   // the counties a mobile or expedition was in count too
        if (s.inside && s.moving && c.mine != c.qth) v.push_back(c.mine);
    };
    r.bonus = [](const Contacts& v, const Station&, Extras& out) {
        bonus_stations(v, out, {"W4CAE"}, 350, PER_BAND_MODE);
        bonus_stations(v, out, {"WW4SF", "K4YTZ"}, 250, PER_BAND_MODE);
    };
    return qsoparty_module(std::move(r));
}
