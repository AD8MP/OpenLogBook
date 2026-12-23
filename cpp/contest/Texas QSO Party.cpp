// Texas QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, txqp.net, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Texas QSO Party";
    r.brief = "TQP";
    r.id = "TXQP";
    r.log = "TXQP";
    r.prefix = "txqp_";
    r.send = "Upload it at txqp.contesting.com";
    r.state = "TX";
    r.state_name = "Texas";
    r.month = 9; r.week = 3;   // the third full weekend of September
    r.periods = {{14, 12}, {38, 6}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 3}};
    r.counties = {
#include "shared/counties/tx_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W on CW and digital, 10 W on phone", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) {
        std::map<Str, std::set<Str>> at;   // the counties each mobile was worked in
        for (auto& c : v) if (c.kind == 'C') at[base_call(c.call)].insert(c.qth);
        for (auto& x : at) if (x.second.size() >= 5) out.push_back({x.first + " in " + std::to_string(x.second.size()) + " counties", 500.0 * (double)(x.second.size() / 5)});
        bonus_activated(v, s, out, 5, 1000);
    };
    return qsoparty_module(std::move(r));
}
