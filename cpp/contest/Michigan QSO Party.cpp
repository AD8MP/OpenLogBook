// Michigan QSO Party (MiQP), a contest module for OpenLogBook. The logging window is shared/qsoparty.cpp; this file is the rules.
// miqp.org/index.php/rules, official-list-of-mults and cabrillo-information, read 23 Dec 2026
#include "shared/qsoparty.h"

ContestModule contest_module() {
    QsoPartyRules r;
    r.title = "Michigan QSO Party";
    r.brief = "MiQP";
    r.id = "MI-QSO-PARTY";
    r.log = "MIQP";
    r.prefix = "miqp_";
    r.send = "Upload it at miqp.org (Submit Log)";
    r.state = "MI";
    r.state_name = "Michigan";
    r.month = 4; r.week = 3;
    r.periods = {{16, 12}};   // noon to midnight in Detroit
    r.days = 7; r.due_hour = true;
    r.modes = {"SSB", "CW"};
    r.groups = {{"CW", {"CW"}, 2}, {"SSB", {"SSB", "USB", "LSB"}, 1}};
    r.mode_line = false;
    r.bands = {"80m", "40m", "20m", "15m", "10m"};
    r.counties = {
#include "shared/michigan_counties.inc"
    };
    r.inset_above = 47.75; r.inset_dlon = -0.35; r.inset_dlat = -0.55;   // Isle Royale (Keweenaw county)
    r.categories = {   // as on the log submission page
        {"SO-LOW", "Fixed SingleOp Low - up to 100 W", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE|CATEGORY-POWER: LOW"},
        {"SO-HIGH", "Fixed SingleOp High - over 100 W", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE|CATEGORY-POWER: HIGH"},
        {"SO-QRP", "Fixed SingleOp QRP - up to 5 W", false, "CATEGORY-OPERATOR: SINGLE-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE|CATEGORY-POWER: QRP"},
        {"MULTI-ONE", "MultiOp Single Transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: ONE"},
        {"MULTI-MULTI", "MultiOp Multi Transmitter", false, "CATEGORY-OPERATOR: MULTI-OP|CATEGORY-STATION: FIXED|CATEGORY-TRANSMITTER: UNLIMITED"},
        {"MOBILE", "Mobile - up to 100 W", true, "CATEGORY-STATION: MOBILE|CATEGORY-TRANSMITTER: ONE|CATEGORY-POWER: LOW"},
        {"ROVER", "Rover - up to 100 W, two or more counties", true, "CATEGORY-STATION: ROVER|CATEGORY-TRANSMITTER: ONE|CATEGORY-POWER: LOW"},
        {"EOC", "Emergency Operations Center", false, "CATEGORY-STATION: FIXED"}};
    return qsoparty_module(std::move(r));
}
