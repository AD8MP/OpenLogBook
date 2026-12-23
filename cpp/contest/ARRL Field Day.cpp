// ARRL Field Day, a contest module for OpenLogBook. The logging window is shared/fieldday.cpp; this file is the rules.
// ARRL Field Day rules as published at arrl.org/field-day (classes A-F, power multipliers, bonus points)
#include "shared/fieldday.h"
#include <algorithm>

ContestModule contest_module() {
    Rules r;
    r.title = "ARRL Field Day";
    r.brief = "Field Day";
    r.id = "ARRL-FD";
    r.log = "FD";
    r.prefix = "fd_";
    r.site = "field-day.arrl.org";
    r.due = "send your entry at field-day.arrl.org (the rules give the deadline)";
    r.due_day = "see the rules";
    r.month = 6; r.start_hour = 18; r.end_hour = 20; r.last_month = 7;
    r.letters = "A-F";
    r.letter = "A";
    r.mx = false;   // Mexican stations send DX
    r.wsjt = true;
    r.class_help = "Class is their number of transmitters and class letter A to F, for example 2A, 1B, 1D or 3F.";
    r.section_help = "Section is their ARRL/RAC section (for example MI, EPA, ONS), or DX.";
    r.cat_label = "Class letter";
    r.cat_w = 46;
    r.cats = {"A - Club or group portable (3 or more people)", "B - One or two person portable", "C - Mobile",
              "D - Home station, commercial power", "E - Home station, emergency power", "F - Emergency Operations Center"};
    r.section_hint = "ARRL/RAC section; DX outside the USA and Canada";
    r.powers = {"HIGH - over 100 W (score x1)", "LOW - 100 W or less (score x2)",
                "QRP - 5 W or less, not on commercial power or a generator (score x5)"};
    r.power_w = 50;
    r.objectives_head = "Bonus points (check the current rules at arrl.org/field-day)";
    r.objectives = {   // the points; for a counted bonus the points for each one, and how many at most
        {"emergency", "100% emergency power: transmitters on it (100 each, up to 20)", 0, false, 100, 20},
        {"media", "Media publicity", 100, false},
        {"public", "Set up in a public place", 100, false},
        {"info_table", "Public information table", 100, false},
        {"sm_message", "Message to the ARRL Section Manager or SEC", 100, false},
        {"relay", "Messages received and relayed (10 each, up to 10)", 0, false, 10, 10},
        {"satellite", "Satellite contact", 100, false},
        {"natural", "Five contacts on natural power (solar, wind...)", 100, false},
        {"w1aw", "Copied the W1AW Field Day bulletin", 100, false},
        {"education", "Educational activity", 100, false},
        {"official", "Visit by an elected official", 100, false},
        {"agency", "Visit by a served agency representative", 100, false},
        {"youth", "Youth taking part (20 each, up to 5)", 0, false, 20, 5},
        {"social", "Social media", 100, false},
        {"safety", "Safety officer (class A)", 100, false},
        {"web", "Entry sent through the web form", 50, false}};
    r.worth = [](const Objective& o) { return std::to_string(o.om) + " points"; };
    r.finish = [objectives = r.objectives](Score& s, const StrVec& ticked) {
        const Str power = u::get(host::settings, "fd_power", "LOW");
        s.mult = power == "QRP" ? 5 : power == "HIGH" ? 1 : 2;
        for (auto& o : objectives) {
            int pts = 0;
            if (o.unit) pts = o.unit * std::min<int>(o.most, (int)u::to_int(u::get(host::settings, "fd_n_" + Str(o.key))).value_or(0));
            else if (std::find(ticked.begin(), ticked.end(), o.key) != ticked.end()) pts = o.om;
            if (pts > 0) { s.done.insert(o.key); s.bonus += pts; }
        }
        s.claimed = s.pts * s.mult + s.bonus;
    };
    r.score_text = [](const Score& s) {
        return u::fmt("Phone %d  -  CW %d  -  Digital %d   =   %d QSO points  x %d power  +  %d bonus   =   claimed score %s", s.ph, s.cw, s.dg,
                      s.pts, s.mult, s.bonus, u::commas((long long)s.claimed).c_str());
    };
    r.after_export = [](const Str&) {
        return Str("Send your entry at field-day.arrl.org: the entry form takes the score summary, and the file as your dupe sheet / log.");
    };
    return fieldday_module(std::move(r));
}
