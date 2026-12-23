// Oklahoma QSO Party, a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// 2026 rules, okqp.contesting.com, read in December 2026
#include "shared/qsoparty.h"
#include <set>
#include <map>
#include <algorithm>

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Oklahoma QSO Party";
    r.brief = "OKQP";
    r.id = "OK-QSO-PARTY";
    r.log = "OKQP";
    r.prefix = "okqp_";
    r.send = "Upload it at okqp.contesting.com";
    r.state = "OK";
    r.state_name = "Oklahoma";
    r.month = 3; r.week = 2;   // the second full weekend of March
    r.periods = {{14, 12}, {38, 8}};
    r.days = 21;
    r.bands = {"80m", "40m", "20m", "15m", "10m", "6m", "2m"};
    r.modes = {"SSB", "CW", "RTTY", "PSK31", "FM"};
    r.groups = {{"Phone", {"SSB", "USB", "LSB", "AM", "FM"}, 2}, {"CW", {"CW"}, 3}, {"Digital", {"RTTY", "PSK31", "PSK63", "OLIVIA", "HELL", "CONTESTI", "PKT", "VARA"}, 3}};
    r.counties = {
#include "shared/counties/ok_counties.inc"
    };
    r.categories = {
        {"SO", "Single operator, fixed", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MS", "Multi-operator, one transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MM", "Multi-operator, several transmitters", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOB", "Oklahoma mobile, not assisted", true, ""},
        {"MOBA", "Oklahoma mobile, assisted (a driver, logger or second operator)", true, ""},
        {"MOBU", "Oklahoma mobile, unlimited", true, ""}};
    r.powers = {{'H', "High - over 100 W", "CATEGORY-POWER: HIGH", 1}, {'L', "Low - up to 100 W", "CATEGORY-POWER: LOW", 1}, {'Q', "QRP - up to 5 W", "CATEGORY-POWER: QRP", 1}};
    r.line_max = 3;
    r.count_in = "CSP"; r.per_in = '1'; r.per_out = '1';
    r.dx = 2;
    r.own_state = true;
    r.dc_is_md = true;
    r.header = [](const Station& s, const Str& mode) {   // one line, in the party's own words
        const Str pw = s.power == 'H' ? "HIGH " : s.power == 'Q' ? "QRP " : "LOW ";
        Str c;
        if (s.inside && s.moving) c = "OKLAHOMA MOBILE " + (s.category == "MOBU" ? Str("UNLIMITED") : (s.category == "MOBA" ? Str("ASSISTED LOW ") : Str("NON-ASSISTED LOW ")) + mode);
        else if (s.inside) c = s.category == "SO" ? "OKLAHOMA FIXED SINGLE-OP " + pw + mode : s.category == "MM" ? Str("OKLAHOMA FIXED MULTI MULTI") : Str("OKLAHOMA FIXED MULTI");
        else c = s.category != "SO" ? Str("NON-OKLAHOMA MULTI-OP") : (s.at == "DX" ? Str("DX SINGLE-OP ") : Str("NON-OKLAHOMA SINGLE-OP ")) + pw + mode;
        return StrVec{"CATEGORY: " + c};
    };
    r.bonus = [](const Contacts& v, const Station& s, Extras& out) { bonus_activated(v, s, out, 10, 500); };
    return qsoparty_module(std::move(r));
}
