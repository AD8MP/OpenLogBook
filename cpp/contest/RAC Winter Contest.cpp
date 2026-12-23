// RAC Winter Contest, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, rac.ca/canadawinter (RAC_CanadaWinterContestRules_2026.pdf), and the RAC Cabrillo format 3.4
#include "shared/qsoparty.h"

namespace {
const StrVec RAC = {"VA2RAC", "VA3RAC", "VE1RAC", "VE3RHQ", "VE4RAC", "VE5RAC", "VE6RAC", "VE7RAC", "VE8RAC", "VE9RAC",
                    "VO1RAC", "VO2RAC", "VY0RAC", "VY1RAC", "VY2RAC"};
Str from_call(const Str& call) {
    if (u::starts(call, "VE0")) return "VE0";
    const Str n = u::get(host::country(call), "dxcc");
    if (n == "211" || n == "252") return "NS";   // Sable Island and St. Paul Island
    return n.empty() || n == "1" ? Str() : Str("DX");
}
}  // namespace

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "RAC Winter Contest";
    r.brief = "RAC Winter";
    r.id = "CANADA-WINTER";
    r.log = "RACWINTER";
    r.prefix = "racw_";
    r.send = "Upload it at contest.rac.ca";
    r.state_name = "Canada";
    r.unit = "province"; r.units = "provinces and territories";
    r.dates = {{2026, 1227}};   // RAC announces the day each year
    r.periods = {{0, 24}};
    r.days = 15;                // the rules give January 11
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "FM", "AM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 10}, {"CW", {"CW"}, 10}};
    r.regions = true;
    r.counties = province_list();
    r.others = {{"VE0", "Canadian maritime mobile"}};
    r.from_call = from_call;
    r.qth_text = "their province or territory (for example ON), VE0 for a Canadian maritime mobile station, or DX for a station outside Canada";
    r.serial = true; r.nr_outside = true;
    r.once = true;
    r.all_work = true;
    r.count_in = "C"; r.per_in = 'X'; r.per_out = 'X';
    r.dx = 0;
    r.points_alone = true;      // without a multiplier it counts as 1
    r.points = [](const Contact& c, const Station&, double) {
        for (auto& s : RAC) if (is_station(c.call, s)) return 20.0;
        return c.kind == 'D' ? 2.0 : 10.0;
    };
    r.categories = {
        {"SOAB", "Single operator, all bands", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOR", "Single operator, all bands, rookie", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED|OVERLAY: ROOKIE"},
        {"SOCW", "Single operator, all bands, CW only", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOPH", "Single operator, all bands, phone only", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOSB", "Single operator, single band", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOA", "Single operator assisted", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: ASSISTED"},
        {"MOST", "Multi-operator, one transmitter", false, "OPERATOR: MULTI-OP|TRANSMITTER: ONE|ASSISTED: ASSISTED"},
        {"MOMT", "Multi-operator, multi-transmitter", false, "OPERATOR: MULTI-OP|TRANSMITTER: MULTI|ASSISTED: ASSISTED"}};
    r.powers = {{'H', "High - over 100 W", "HIGH"}, {'L', "Low - up to 100 W", "LOW"}, {'Q', "QRP - up to 5 W", "QRP"}};
    static const std::vector<Category> cats = r.categories;
    r.header = [](const Station& s, const Str&) {
        StrVec v;
        for (auto& c : cats) if (s.category == c.key) for (auto& x : u::split(c.cabrillo, '|', true)) v.push_back("CATEGORY-" + x);
        v.push_back(Str("CATEGORY-POWER: ") + (s.power == 'H' ? "HIGH" : s.power == 'Q' ? "QRP" : "LOW"));
        v.push_back("CATEGORY-BAND: " + (s.category == "SOSB" ? s.bands : Str("ALL")));
        v.push_back(Str("CATEGORY-MODE: ") + (s.category == "SOCW" ? "CW" : s.category == "SOPH" ? "SSB" : "MIXED"));
        return v;
    };
    r.country_location = true;
    r.vhf_khz = true;
    return qsoparty_module(std::move(r));
}
