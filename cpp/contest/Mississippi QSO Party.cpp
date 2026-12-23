// Mississippi QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2027 rules, msqso.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Mississippi QSO Party";
    r.brief = "MSQP";
    r.id = "MS-QSO-PARTY";
    r.log = "MSQP";
    r.prefix = "msqp_";
    r.send = "Upload it at msqso.org/upload";
    r.state = "MS";
    r.state_name = "Mississippi";
    r.month = 4; r.week = 1;   // the first full weekend of April
    r.periods = {{11, 18}};
    r.days = 12; r.due_hour = true;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m"};
    r.modes = {"SSB", "CW", "RTTY", "FT8", "FT4"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 2}, {"RTTY", {"RTTY"}, 2}, {"FT4/FT8", {"FT8", "FT4"}, 1}};
    r.counties = {
#include "shared/counties/ms_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator with a driver", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MOBN", "Mobile, single operator without a driver", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"MO", "Unlimited operators and transceivers, fixed", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"PORM", "Unlimited operators and transceivers, portable", true, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: UNLIMITED"}};
    r.line_max = 4;
    r.provinces = {{"AB", "Alberta"}, {"BC", "British Columbia"}, {"LB", "Labrador"}, {"MB", "Manitoba"}, {"NB", "New Brunswick"}, {"NF", "Newfoundland"},
                   {"NS", "Nova Scotia"}, {"NT", "Northwest Territories"}, {"NU", "Nunavut"}, {"ON", "Ontario"}, {"PE", "Prince Edward Island"},
                   {"QC", "Quebec"}, {"SK", "Saskatchewan"}, {"YT", "Yukon"}};
    r.grid_modes = {"FT8", "FT4"}; r.grids_out = {"EM41", "EM42", "EM43", "EM44", "EM50", "EM51", "EM52", "EM53", "EM54"};
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.dc_is_md = true;
    r.by_county = true;
    r.points_alone = true;
    r.mults = [](const Contact& c, const Station&, StrVec& v) { if (c.group == "FT4/FT8") v.clear(); };
    return qsoparty_module(std::move(r));
}
