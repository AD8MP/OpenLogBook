// Kentucky QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules (draft), kyqsoparty.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Kentucky QSO Party";
    r.brief = "KYQP";
    r.id = "KYQP";
    r.log = "KYQP";
    r.prefix = "kyqp_";
    r.send = "Upload it at kyqsoparty.org (Log Submission)";
    r.state = "KY";
    r.state_name = "Kentucky";
    r.month = 6; r.week = 1;   // the first full weekend of June
    r.periods = {{13, 12}};
    r.days = 14;
    r.bands = {"80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}};
    r.counties = {
#include "shared/counties/ky_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Multi-operator", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBM", "Mobile, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"},
        {"EXPM", "Expedition, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: EXPEDITION"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 3}};
    r.line_max = 4;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 0;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) {
        bonus_stations(v, out, {"K4KCG"}, 100, PER_BAND_MODE);
        if (!v.empty()) out.push_back({"log uploaded online", 100});
    };
    return qsoparty_module(std::move(r));
}
