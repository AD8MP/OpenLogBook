// Missouri QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, w0ma.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Missouri QSO Party";
    r.brief = "MOQP";
    r.id = "MO-QSO-PARTY";
    r.log = "MOQP";
    r.prefix = "moqp_";
    r.send = "Send it through w0ma.org or e-mail it to moqsoparty@w0ma.org";
    r.state = "MO";
    r.state_name = "Missouri";
    r.month = 4; r.week = 1;   // the first full weekend of April
    r.periods = {{14, 14}, {38, 6}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 2}};
    r.counties = {
#include "shared/counties/mo_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"},
        {"EXPM", "Expedition, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: EXPEDITION"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"}};
    r.powers = {{'H', "High - over 150 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 150 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 4;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 1;
    r.dc_is_md = true;
    r.more_mults = [](const Contacts& v, const Station& s, Extras& out) {   // a mobile's own counties, with 50 contacts or more
        std::map<Str, int> n;
        std::set<Str> worked;
        for (auto& c : v) { n[c.mine]++; if (c.kind == 'C') worked.insert(c.qth); }
        int k = 0;
        for (auto& x : n) k += x.second >= 50 && !worked.count(x.first);
        if (s.inside && s.moving && k) out.push_back({"counties you made 50 or more contacts from", (double)k});
    };
    r.bonus = [](const Contacts& v, const Station&, Extras& out) {
        bonus_stations(v, out, {"W0MA", "K0GQ"}, 100, ONCE);
        int day = 0;
        for (auto& c : v) { int h = (int)(c.when / 3600 % 24); day += (c.band == "40m" || c.band == "80m") && h >= 14 && h < 20; }
        if (day) out.push_back({"daytime contacts on 40 and 80 m", (double)std::min(day, 250)});
        if (!v.empty()) out.push_back({"Cabrillo log sent electronically", 100});
    };
    return qsoparty_module(std::move(r));
}
