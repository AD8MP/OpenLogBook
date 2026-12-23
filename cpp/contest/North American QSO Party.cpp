// North American QSO Party (CW, SSB and RTTY, twice a year each), a contest module for OpenLogBook. The logging window is
// shared/qsoparty.cpp; this file is the rules. 2027 rules, ncjweb.com/NAQP-Rules.pdf, with the multiplier list of the NAQP log form
#include "shared/qsoparty.h"
#include <algorithm>
#include <cmath>

namespace {
const std::vector<PlaceName> COUNTRIES = {
    {"4U1U", "United Nations, New York"}, {"6Y", "Jamaica"}, {"8P", "Barbados"}, {"C6", "Bahamas"}, {"CM", "Cuba"}, {"CY9", "St. Paul Island"},
    {"CY0", "Sable Island"}, {"FG", "Guadeloupe"}, {"FJ", "Saint Barthelemy"}, {"FM", "Martinique"}, {"FO", "Clipperton Island"},
    {"FP", "St. Pierre and Miquelon"}, {"FS", "Saint Martin"}, {"HH", "Haiti"}, {"HI8", "Dominican Republic"}, {"HK0", "San Andres and Providencia"},
    {"HP", "Panama"}, {"HR", "Honduras"}, {"J3", "Grenada"}, {"J6", "St. Lucia"}, {"J7", "Dominica"}, {"J8", "St. Vincent"},
    {"KG4", "Guantanamo Bay"}, {"KP1", "Navassa Island"}, {"KP2", "US Virgin Islands"}, {"KP4", "Puerto Rico"}, {"KP5", "Desecheo Island"},
    {"OX", "Greenland"}, {"PJ5", "Saba and St. Eustatius"}, {"PJ7", "Sint Maarten"}, {"TG", "Guatemala"}, {"TI", "Costa Rica"},
    {"TI9", "Cocos Island"}, {"V2", "Antigua and Barbuda"}, {"V3", "Belize"}, {"V4", "St. Kitts and Nevis"}, {"VP2E", "Anguilla"},
    {"VP2M", "Montserrat"}, {"VP2V", "British Virgin Islands"}, {"VP5", "Turks and Caicos Islands"}, {"VP9", "Bermuda"}, {"XE", "Mexico"},
    {"XF4", "Revillagigedo"}, {"YN", "Nicaragua"}, {"YS", "El Salvador"}, {"YV0", "Aves Island"}, {"ZF", "Cayman Islands"}};
Str from_call(const Str& call) {
    if (u::ends(call, "/MM") || u::ends(call, "/AM")) return "DX";   // no multiplier
    const Row c = host::country(call);
    const Str n = u::get(c, "dxcc");
    if (n.empty() || n == "1" || n == "291") return "";   // ask: any state or province
    if (n == "6") return "AK";
    if (n == "110") return "HI";
    Str p = u::upper(u::get(c, "prefix"));
    p = p.substr(0, p.find('/'));
    if (u::get(c, "cont") == "NA") {
        if (p == "HI") return "HI8";
        if (p == "CO") p = "CM";
        for (auto& x : COUNTRIES) if (x.code == p) return p;
        return "";
    }
    return "DX";
}
Str time_on(const Contacts& v) {   // a break counts when the contacts are 31 minutes or more apart
    if (v.size() < 2) return "";
    std::vector<int64_t> t;
    for (auto& c : v) t.push_back(c.when / 60);
    std::sort(t.begin(), t.end());
    int64_t on = t.back() - t.front() + 1;
    for (size_t i = 1; i < t.size(); i++) if (t[i] - t[i - 1] >= 31) on -= t[i] - t[i - 1] - 1;
    return u::fmt("Operating time: %d h %02d min. Single operators may use 10 of the 12 hours.", (int)(on / 60), (int)(on % 60));
}
}  // namespace

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "North American QSO Party";
    r.brief = "NAQP";
    r.log = "NAQP";
    r.prefix = "naqp_";
    r.send = "Upload it at ncjweb.com/naqplogsubmit";
    r.state_name = "North America";
    r.unit = "state or province"; r.units = "states and provinces";
    const StrVec six = {"160m", "80m", "40m", "20m", "15m", "10m"}, five(six.begin() + 1, six.end());
    const Group cw = {"CW", {"CW"}, 1}, ssb = {"SSB", {"SSB", "USB", "LSB"}, 1}, rtty = {"RTTY", {"RTTY"}, 1};
    r.meetings = {{"CW-JAN", "January CW", 1, 2, "NAQP-CW", cw, six}, {"SSB-JAN", "January SSB", 1, 3, "NAQP-SSB", ssb, six},
                  {"RTTY-FEB", "February RTTY", 2, -1, "NAQP-RTTY", rtty, five}, {"RTTY-JUL", "July RTTY", 7, 3, "NAQP-RTTY", rtty, five},
                  {"CW-AUG", "August CW", 8, 1, "NAQP-CW", cw, six}, {"SSB-AUG", "August SSB", 8, 3, "NAQP-SSB", ssb, six}};
    r.id = "NAQP-CW"; r.month = 1; r.week = 2; r.groups = {cw}; r.bands = six; r.modes = {"CW"};   // until one is chosen
    r.periods = {{18, 12}};
    r.days = 5;
    r.due_hour = true;
    r.regions = true;
    r.counties = state_list();
    for (auto& p : province_list()) r.counties.push_back(p);
    r.others = COUNTRIES;
    r.others_in = true;
    r.others_name = "other countries";
    r.sent_as = {{"HI8", "HI"}, {"4U1U", "4U1/u"}};
    r.from_call = from_call;
    r.qth_text = "their state or province (for example MI), the prefix of another North American country (for example XE), or DX outside North America";
    r.rst = false; r.name = true;
    r.once = true;
    r.count_in = "CR"; r.per_in = 'B'; r.per_out = 'B';
    r.dx = 0;
    r.categories = {
        {"SO", "Single operator", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOA", "Single operator assisted", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: ASSISTED"},
        {"M2", "Multi-operator, two transmitters", false, "OPERATOR: MULTI-OP|TRANSMITTER: TWO|ASSISTED: ASSISTED"}};
    r.powers = {{'L', "Low - up to 100 W", "LOW"}, {'Q', "QRP - up to 5 W", "QRP"}, {'H', "Over 100 W - check log only", "HIGH"}};
    static const std::vector<Category> cats = r.categories;
    r.header = [](const Station& s, const Str& mode) {
        StrVec v;
        for (auto& c : cats) if (s.category == c.key) for (auto& x : u::split(c.cabrillo, '|', true)) v.push_back("CATEGORY-" + x);
        v.push_back("CATEGORY-BAND: ALL");
        v.push_back(Str("CATEGORY-POWER: ") + (s.power == 'H' ? "HIGH" : s.power == 'Q' ? "QRP" : "LOW"));
        v.push_back("CATEGORY-MODE: " + (mode == "DIGI" ? Str("RTTY") : mode));
        v.push_back("CATEGORY-STATION: FIXED");
        return v;
    };
    r.note = time_on;
    return qsoparty_module(std::move(r));
}
