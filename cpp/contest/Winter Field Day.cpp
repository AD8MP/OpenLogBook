// Winter Field Day, a contest module for OpenLogBook. The logging window is shared/fieldday.cpp; this file is the rules.
// Winter Field Day 2027 rules, version 3 (4 Oct 2026), winterfieldday.org/sop.php
#include "shared/fieldday.h"
#include <algorithm>

ContestModule contest_module() {
    Rules r;
    r.title = "Winter Field Day";
    r.brief = "WFD";
    r.id = "WFD";
    r.log = "WFD";
    r.prefix = "wfd_";
    r.site = "winterfieldday.org";
    r.due = "logs are due by 1 March 2359Z";
    r.due_day = "Mar 1 2359Z";
    r.month = 1; r.start_hour = 16; r.end_hour = 21; r.last_month = 2;
    r.letters = "HIOM";
    r.letter = "O";
    r.mx = true;
    r.wsjt = false;
    r.class_help = "Class is their number of transmitters and category letter, for example 2O, 1H, 3I or 1M.";
    r.section_help = "Section is their ARRL/RAC section (for example MI, EPA, ONS), MX or DX.";
    r.cat_label = "Category";
    r.cat_hint = "where most of your stations are";
    r.cat_w = 12;
    r.cats = {"H - Home", "I - Indoor", "O - Outdoor", "M - Mobile"};
    r.section_hint = "ARRL/RAC section; MX in Mexico; DX elsewhere";
    r.powers = {"LOW - up to 100 W", "QRP - 10 W phone, 5 W CW/digital"};
    r.power_w = 26;
    r.objectives_head = "Objectives completed (the ones marked \"from the log\" are counted for you)";
    r.objectives = {   // the number is the objective multiplier (OM)
        {"equip_alt", "Operate station equipment on alternative power", 1, false},
        {"all_alt", "Operate 100% on alternative power", 2, false},
        {"away", "Operate away from home (more than 1/2 mile)", 3, false},
        {"antennas", "Deploy multiple antennas and make a contact on each", 1, false},
        {"sstv", "Send and receive the WFD SSTV image", 2, false},
        {"xband", "Make three contacts on a cross-band repeater", 3, false},
        {"winlink", "Send and receive a Winlink email", 1, false},
        {"bulletin", "Copy the Winter Field Day Bulletin", 1, false},
        {"six_hours", "Operate six continuous hours", 2, false},
        {"bands6", "Three contacts on at least 6 bands (from the log)", 6, true},
        {"bands12", "Three contacts on at least 12 bands (from the log)", 6, true},
        {"modes", "Use multiple modes (from the log)", 2, true},
        {"qrp", "Operate the event QRP (power setting)", 4, true}};
    r.worth = [](const Objective& o) { return "OM " + std::to_string(o.om); };
    r.finish = [objectives = r.objectives](Score& s, const StrVec& ticked) {
        auto has = [&](const Str& k) { return std::find(ticked.begin(), ticked.end(), k) != ticked.end(); };
        for (auto& o : objectives) {
            const Str k = o.key;
            bool on;
            if (k == "bands6") on = s.bands3 >= 6;
            else if (k == "bands12") on = s.bands3 >= 12;
            else if (k == "modes") on = s.groups.size() >= 2;
            else if (k == "qrp") on = u::get(host::settings, "wfd_power", "LOW") == "QRP";
            else on = has(k);
            if (k == "equip_alt" && has("all_alt")) on = true;   // included in 100%
            if (on) { s.done.insert(k); s.om += o.om; }
        }
        s.claimed = s.pts * (s.om + 1);
    };
    r.score_text = [](const Score& s) {
        return u::fmt("Phone %d  -  CW %d  -  Digital %d   =   %d QSO points      Objectives OM %d (+1)      Claimed score %s", s.ph, s.cw,
                      s.dg, s.pts, s.om, u::commas((long long)s.claimed).c_str()) + "      Bands with 3+ contacts: " + std::to_string(s.bands3);
    };
    r.after_export = [](const Str& file) {
        return "Upload it at winterfieldday.org (Submit a log) by 1 March 2359Z. The file name must be the callsign you used (" + file + ").";
    };
    return fieldday_module(std::move(r));
}
