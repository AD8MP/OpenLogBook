// ARRL RTTY Roundup, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// Rules version 3.1, contests.arrl.org/ContestRules/RTTY-RU-Rules.pdf, with the state, province and section lists of contests.arrl.org
#include "shared/qsoparty.h"
#include <algorithm>

namespace {
Str entity(const Str& call) { return u::get(host::country(call), "dxcc"); }
Str from_call(const Str& call) {
    const Str n = entity(call);
    if (n == "6") return "AK";
    if (n == "110") return "HI";
    if (n.empty() || n == "291") return "";   // ask: any state
    if (n != "1") return "DX";
    return u::starts(call, "VO1") ? "NF" : u::starts(call, "VO2") ? "LB" : "";
}
// a DXCC entity counts under one name whatever the callbook calls it; the US and Canada count by state and province only
void mults(const Contact& c, const Station&, StrVec& v) {
    if (c.kind != 'D') return;
    v.clear();
    if (u::ends(c.call, "/MM") || u::ends(c.call, "/AM")) return;   // only the point
    const Str n = entity(c.call);
    if (n == "1" || n == "291") return;
    if (n == "6" || n == "110") { v.push_back(n == "6" ? "AK" : "HI"); return; }
    const Str name = u::get(host::country(c.call), "country");
    v.push_back("country:" + (name.empty() ? c.country : name));
}
StrVec sections(const Str& at) {
    static const std::map<Str, StrVec> many = {
        {"CA", {"EB", "LAX", "ORG", "SB", "SCV", "SDG", "SF", "SJV", "SV"}}, {"FL", {"NFL", "SFL", "WCF"}}, {"MA", {"EMA", "WMA"}},
        {"MD", {"MDC"}}, {"DC", {"MDC"}}, {"NJ", {"NNJ", "SNJ"}}, {"NY", {"ENY", "NLI", "NNY", "WNY"}}, {"PA", {"EPA", "WPA"}},
        {"TX", {"NTX", "STX", "WTX"}}, {"WA", {"EWA", "WWA"}}, {"HI", {"PAC"}}, {"ON", {"GH", "ONE", "ONN", "ONS"}}, {"NF", {"NL"}},
        {"LB", {"NL"}}, {"NT", {"TER"}}, {"NU", {"TER"}}, {"YT", {"TER"}}, {"DX", {"DX", "PAC", "PR", "VI"}}};
    auto i = many.find(at);
    return i == many.end() ? StrVec{at} : i->second;
}
// Single operators: 24 hours from the first contact, not counting the two longest breaks of 30 minutes or more without a contact
Limit limit(const std::vector<int64_t>& times, const Station& st) {
    Limit l;
    if (times.empty() || !u::starts(st.category, "SO")) return l;
    struct Break { int64_t from, minutes; };
    std::vector<Break> b;
    std::vector<int64_t> t;
    for (auto x : times) t.push_back(x / 60);
    for (size_t i = 1; i < t.size(); i++) if (t[i] - t[i - 1] > 30) b.push_back({t[i - 1], t[i] - t[i - 1] - 1});
    std::stable_sort(b.begin(), b.end(), [](const Break& x, const Break& y) { return x.minutes > y.minutes; });
    const size_t all = b.size();
    if (b.size() > 2) b.resize(2);
    auto on = [&](int64_t m) { int64_t n = m - t[0] + 1; for (auto& x : b) if (x.from < m) n -= x.minutes; return n; };
    for (auto m : t) if (on(m) <= 24 * 60) l.last = m * 60 + 59;
    const int64_t used = on(t.back());
    auto hm = [](int64_t m) { return u::fmt("%d h %02d min", (int)(m / 60), (int)(m % 60)); };
    l.note = "Operating time: " + hm(used) + ". Single operators may use 24 of the 30 hours.\n";
    for (auto& x : b) l.note += "    Break of " + hm(x.minutes) + " from " + u::fmt("%02d%02dZ", (int)((x.from + 1) / 60 % 24), (int)((x.from + 1) % 60)) + "\n";
    if (all > 2) l.note += "Only the two longest breaks count; " + std::to_string(all - 2) + " more counted as operating time.\n";
    if (used > 24 * 60) l.note += "Contacts after the 24 hours bring no points. They stay in the log file, for the other stations.\n";
    return l;
}
}  // namespace

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "ARRL RTTY Roundup";
    r.brief = "RTTY RU";
    r.id = "ARRL-RTTY";
    r.log = "RTTYRU";
    r.prefix = "rttyru_";
    r.send = "Upload it at contest-log-submission.arrl.org";
    r.state_name = "the US or Canada";
    r.unit = "state or province"; r.units = "states and provinces";
    r.month = 1; r.week = 1;
    r.never_first = true;
    r.periods = {{18, 30}};
    r.days = 5;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.modes = {"RTTY"};
    r.groups = {{"RTTY", {"RTTY"}, 1}};
    r.regions = true;
    for (auto& s : state_list()) if (Str(s.code) != "AK" && Str(s.code) != "HI") r.counties.push_back(s);
    for (auto& p : province_list()) {
        if (Str(p.code) != "NL") { r.counties.push_back(p); continue; }
        r.counties.push_back({"NF", "Newfoundland", nullptr, "NL"});
        r.counties.push_back({"LB", "Labrador", nullptr, "NL"});
    }
    r.others = {{"AK", "Alaska"}, {"HI", "Hawaii"}};   // DXCC entities here: they send a number
    r.others_name = "(Alaska, Hawaii)";
    r.from_call = from_call;
    r.also = {{"NL", "NF"}, {"NFLD", "NF"}, {"LAB", "LB"}, {"PEI", "PE"}, {"NWT", "NT"}, {"PQ", "QC"}, {"QUE", "QC"}, {"ONT", "ON"}, {"YUK", "YT"}};
    r.qth_text = "their state or province (for example OH), AK, HI, or DX for a station in another country";
    r.serial = true; r.nr_outside = true;
    r.once = true;
    r.all_work = true;
    r.count_in = "CR"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.mults = mults;
    r.limit = limit;
    r.sections = sections;
    r.two_radios = {"M2"};
    r.categories = {
        {"SO", "Single operator", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: NON-ASSISTED"},
        {"SOU", "Single operator unlimited (uses spots)", false, "OPERATOR: SINGLE-OP|TRANSMITTER: ONE|ASSISTED: ASSISTED"},
        {"MS", "Multi-operator, one transmitter", false, "OPERATOR: MULTI-OP|TRANSMITTER: ONE|ASSISTED: ASSISTED"},
        {"M2", "Multi-operator, two transmitters", false, "OPERATOR: MULTI-OP|TRANSMITTER: TWO|ASSISTED: ASSISTED"},
        {"MM", "Multi-operator, multi-transmitter", false, "OPERATOR: MULTI-OP|TRANSMITTER: UNLIMITED|ASSISTED: ASSISTED"}};
    r.powers = {{'H', "High - over 100 W", "HIGH"}, {'L', "Low - up to 100 W", "LOW"}, {'Q', "QRP - up to 5 W", "QRP"}};
    static const std::vector<Category> cats = r.categories;
    r.header = [](const Station& s, const Str&) {
        StrVec v;
        for (auto& c : cats) if (s.category == c.key) for (auto& x : u::split(c.cabrillo, '|', true)) v.push_back("CATEGORY-" + x);
        const bool high = s.category == "M2" || s.category == "MM";   // these have high power only, and QRP is for single operators
        v.push_back(Str("CATEGORY-POWER: ") + (high || s.power == 'H' ? "HIGH" : s.power == 'Q' && s.category != "MS" ? "QRP" : "LOW"));
        v.push_back("CATEGORY-BAND: ALL");
        v.push_back("CATEGORY-MODE: RTTY");
        v.push_back("CATEGORY-STATION: FIXED");
        return v;
    };
    r.country_location = false;
    return qsoparty_module(std::move(r));
}
