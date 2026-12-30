// ARRL School Club Roundup (February and October), a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp;
// this file is the rules. Rules of arrl.org/school-club-roundup for 2027, the 2026 summary sheet and the SCR Cabrillo format 0.96
#include "shared/qsoparty.h"
#include <algorithm>

namespace {
Str entity(const Str& call) { return u::get(host::country(call), "dxcc"); }
Str from_call(const Str& call) {
    const Str n = entity(call);
    if (n.empty() || n == "1" || n == "291") return "";   // ask: any state or province
    return n == "6" ? "AK" : n == "110" ? "HI" : "DX";
}
// states, provinces and DXCC entities once each; every club station counts 2 and every school 5
void mults(const Contact& c, const Station&, StrVec& v) {
    if (c.kind == 'D') {
        v.clear();
        const Str n = entity(c.call);
        if (n == "6" || n == "110") v.push_back(n == "6" ? "AK" : "HI");
        else if (n != "1" && n != "291" && !u::ends(c.call, "/MM") && !u::ends(c.call, "/AM")) {
            const Str name = u::get(host::country(c.call), "country");
            v.push_back("country:" + (name.empty() ? c.country : name));
        }
    }
    if (c.cls == "C") v.push_back("Club:" + c.call);
    if (c.cls == "S") v.push_back("School:" + c.call);
}
Str hm(int64_t m) { return u::fmt("%d h %02d min", (int)(m / 60), (int)(m % 60)); }
// At most 24 hours count, and a station may operate 6 hours in any 24. Breaks of 10 minutes or more without a contact are not counted.
Limit limit(const std::vector<int64_t>& times, const Station&) {
    Limit l;
    if (times.empty()) return l;
    std::vector<int64_t> t, sum;   // minutes, and the operating time up to and with each
    for (auto x : times) if (t.empty() || x / 60 != t.back()) t.push_back(x / 60);
    for (size_t i = 0; i < t.size(); i++) sum.push_back(i ? sum.back() + (t[i] - t[i - 1] > 10 ? 1 : t[i] - t[i - 1]) : 1);
    auto upto = [&](int64_t m) -> int64_t {   // the operating time until the end of any minute
        size_t j = std::upper_bound(t.begin(), t.end(), m) - t.begin();
        if (!j) return 0;
        return sum[j - 1] + (j < t.size() && t[j] - t[j - 1] <= 10 ? m - t[j - 1] : 0);
    };
    int64_t most = 0;
    for (size_t i = 0; i < t.size(); i++) {
        most = std::max(most, sum[i] - upto(t[i] - 1440));
        if (sum[i] <= 24 * 60) l.last = t[i] * 60 + 59;
    }
    l.note = "Operating time: " + hm(sum.back()) + " of 24 h. Breaks of 10 minutes or more are left out.\n";
    if (sum.back() > 24 * 60) l.note += "Contacts after the 24 hours bring no points.\n";
    l.note += "Most in any 24 hours: " + hm(most) + " of 6 h." + (most > 6 * 60 ? " THIS IS MORE THAN THE RULES ALLOW." : "") + "\n";
    return l;
}
Str for_the_form(const Contacts& v) {   // what the summary asks for and the lines above do not show
    std::set<Str> states, provinces, seen;
    std::map<Str, int> modes;
    static const std::set<Str> ve = [] { std::set<Str> s; for (auto& p : province_list()) s.insert(p.code); return s; }();
    for (auto& c : v) {
        if (c.kind == 'C') (ve.count(c.qth) ? provinces : states).insert(c.qth);
        if (c.group == "Digital") modes[c.mode]++;
    }
    Str o = "\nStates: " + std::to_string(states.size()) + ", provinces and territories: " + std::to_string(provinces.size()) + "\n";
    for (auto& [m, n] : modes) o += m + " contacts: " + std::to_string(n) + "\n";
    return o;
}
}  // namespace

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "School Club Roundup";
    r.brief = "SCR";
    r.id = "ARRL-SCR";
    r.log = "SCR";
    r.prefix = "scr_";
    r.send = "Enter your score and log on the School Club Roundup submission page at contests.arrl.org";
    r.state_name = "the US or Canada";
    r.unit = "state or province"; r.units = "states and provinces";
    r.weekday = 1;                  // the second and the third Monday
    r.meetings = {{"FEB", "February", 2, 2, "ARRL-SCR", {}, {}}, {"OCT", "October", 10, 3, "ARRL-SCR", {}, {}}};
    r.month = 2; r.week = 2;
    r.periods = {{13, 107}};
    r.days = 15;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m", "1.25m", "70cm", "33cm", "23cm"};
    r.modes = {"SSB", "CW", "FM", "AM", "RTTY", "PSK31", "PSK63", "OLIVIA", "CONTESTI", "HELL", "PKT", "VARA", "JS8", "DMR", "DSTAR", "C4FM", "FREEDV"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM", "DMR", "DSTAR", "C4FM", "FREEDV", "M17"}, 1}, {"CW", {"CW"}, 2},
                {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "CONTESTI", "HELL", "PKT", "VARA", "JS8"}, 2}};
    r.regions = true;
    for (auto& s : state_list()) if (Str(s.code) != "DC") r.counties.push_back(s);
    for (auto& p : province_list()) r.counties.push_back(p);
    r.from_call = from_call;
    r.also = {{"DC", "MD"}, {"NF", "NL"}, {"LB", "NL"}, {"PEI", "PE"}, {"NWT", "NT"}, {"PQ", "QC"}, {"ONT", "ON"}};
    r.qth_text = "their state or province (for example OH), or DX for a station in another country, Puerto Rico and the other US territories too";
    r.classes = {"I", "C", "S"};
    r.once = true;
    r.all_work = true;
    r.count_in = "C"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.mults = mults;
    r.weight = [](const Str& k) { return u::starts(k, "School:") ? 5 : u::starts(k, "Club:") ? 2 : 1; };
    r.limit = limit;
    r.note = for_the_form;
    r.categories = {
        {"I", "Individual", false, "CLASS-I"},
        {"C", "Club or group, not a school", false, "CLASS-C"},
        {"S-EL", "School - elementary", false, "CLASS-S-EL"},
        {"S-JH", "School - middle, intermediate or junior high", false, "CLASS-S-JH"},
        {"S-HS", "School - senior high", false, "CLASS-S-HS"},
        {"S-UN", "School - college or university", false, "CLASS-S-UN"}};
    static const std::vector<Category> cats = r.categories;
    r.header = [](const Station& s, const Str&) {
        StrVec v;
        for (auto& c : cats) if (s.category == c.key) v.push_back(Str("CATEGORY-STATION: ") + c.cabrillo);
        return v;
    };
    r.digital = "RY";               // the SCR format has PH, CW and RY only
    return qsoparty_module(std::move(r));
}
