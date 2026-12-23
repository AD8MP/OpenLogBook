// Hawaii QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, hawaiiqsoparty.org, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Hawaii QSO Party";
    r.brief = "HQP";
    r.id = "HI-QSO-PARTY";
    r.log = "HIQP";
    r.prefix = "hiqp_";
    r.send = "Upload it at hqp.contesting.com";
    r.state = "HI";
    r.state_name = "Hawaii";
    r.unit = "district"; r.units = "districts";
    r.month = 8; r.week = 4;   // the fourth full weekend of August
    r.periods = {{16, 36}};
    r.days = 14;
    r.bands = {"160m", "80m", "40m", "20m", "15m", "10m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FT8", "FT4"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA", "FT8", "FT4", "JS8", "Q65", "FST4", "JT65", "JT9", "MSK144"}, 3}};
    r.counties = {
#include "shared/counties/hi_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.grid_modes = {"FT8", "FT4"};
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = 'B';
    r.dx = 2;
    return qsoparty_module(std::move(r));
}
