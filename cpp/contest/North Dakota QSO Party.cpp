// North Dakota QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, ndarrlsection.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "North Dakota QSO Party";
    r.brief = "NDQP";
    r.id = "ND-QSO-PARTY";
    r.log = "NDQP";
    r.prefix = "ndqp_";
    r.send = "E-mail it to fettigrd@gmail.com";
    r.state = "ND";
    r.state_name = "North Dakota";
    r.month = 4; r.week = 2;   // the second full weekend of April
    r.periods = {{18, 24}};
    r.days = 34;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 1}, {"CW", {"CW"}, 1}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 1}};
    r.counties = {
#include "shared/counties/nd_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MOB", "Mobile, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE"},
        {"POR", "Portable, single operator", true, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: PORTABLE|CATEGORY-TRANSMITTER: ONE"}};
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 0;
    return qsoparty_module(std::move(r));
}
