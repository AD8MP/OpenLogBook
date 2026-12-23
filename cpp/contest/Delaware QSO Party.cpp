// Delaware QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, fsarc.org/qsoparty, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Delaware QSO Party";
    r.brief = "DEQP";
    r.id = "DE-QSO-PARTY";
    r.log = "DEQP";
    r.prefix = "deqp_";
    r.send = "E-mail it to qsoparty@gmail.com";
    r.state = "DE";
    r.state_name = "Delaware";
    r.month = 5; r.week = 1;   // the first full weekend of May
    r.periods = {{17, 31}};
    r.days = 30;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 2}};
    r.counties = {
#include "shared/counties/de_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 3}};
    r.count_in = "SP"; r.per_in = 'B'; r.per_out = 'B';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.digital = "RY";
    r.points = [](const Contact&, const Station& s, double pts) { return s.inside ? pts : pts * 10; };
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { if (!v.empty()) out.push_back({"log sent electronically", 50}); };
    return qsoparty_module(std::move(r));
}
