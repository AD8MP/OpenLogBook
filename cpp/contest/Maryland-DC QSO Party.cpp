// Maryland-DC QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// August 2024 rules, w3vpr.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Maryland-DC QSO Party";
    r.brief = "MDCQP";
    r.id = "MDC-QSO-PARTY";
    r.log = "MDCQP";
    r.prefix = "mdcqp_";
    r.send = "Send it through w3vpr.org";
    r.state = "MD";
    r.state_name = "Maryland and DC";
    r.unit = "jurisdiction"; r.units = "jurisdictions";
    r.month = 8; r.week = 2;   // the second full weekend of August
    r.periods = {{14, 14}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 3}};
    r.counties = {
#include "shared/counties/md_counties.inc"
    };
    r.categories = {
        {"SO", "Fixed station", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE", 1},
        {"CLUB", "Club station", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE", 1},
        {"MOB", "Mobile", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE", 2},
        {"POR", "Portable", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE", 3},
        {"ROV", "Rover - three or more counties", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE", 4}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 2}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 3}};
    r.rst = false;
    r.line_max = 2;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.bonus = [](const Contacts& v, const Station&, Extras& out) {
        bonus_stations(v, out, {"W3VPR"}, 50, ONCE);
        const int n = counties_worked(v);
        if (n >= 25) out.push_back({"all 25 jurisdictions", 500});
        else if (n >= 13) out.push_back({"13 or more jurisdictions", 250});
    };
    return qsoparty_module(std::move(r));
}
