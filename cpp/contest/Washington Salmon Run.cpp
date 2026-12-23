// Washington Salmon Run, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, salmonrun.wwdxc.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Washington Salmon Run";
    r.brief = "Salmon Run";
    r.id = "WA-SALMON-RUN";
    r.log = "WASR";
    r.prefix = "wasr_";
    r.send = "Upload it at srlogs.wwdxc.org";
    r.state = "WA";
    r.state_name = "Washington";
    r.month = 9; r.week = 3;   // the third full weekend of September
    r.periods = {{16, 15}, {40, 8}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m"};
    r.modes = {"SSB", "CW", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}};
    r.counties = {
#include "shared/counties/wa_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"M2", "Multi-operator, two transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: TWO"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"EXP", "Expedition, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: EXPEDITION|CATEGORY-TRANSMITTER: ONE"},
        {"EXPM", "Expedition, multi-operator", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: EXPEDITION"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2; r.dx_max = 10;
    r.dc_is_md = true;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) { bonus_stations(v, out, {"W7DX"}, 500, PER_MODE); };
    return qsoparty_module(std::move(r));
}
