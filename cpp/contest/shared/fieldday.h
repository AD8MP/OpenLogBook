// The logging window for contests with a class and an ARRL/RAC section as the exchange, scored once per band and mode group
// (Winter Field Day, ARRL Field Day). The contest's own file fills in the Rules; everything else is in fieldday.cpp.
#pragma once
#include "module.h"

// something ticked in Event settings: an objective or a bonus. For a counted one (unit): value for each, up to most of them.
struct Objective { const char* key; const char* text; int om; bool automatic; int unit = 0, most = 0; };

struct Score {
    int ph = 0, cw = 0, dg = 0, practice = 0, pts = 0, om = 0, claimed = 0, bands3 = 0;
    int mult = 1, bonus = 0;
    std::set<Str> done;     // objective keys counted
    std::set<Str> groups;   // mode groups with a contact: PH, CW, DG
};

struct Rules {
    Str title;              // "Winter Field Day"
    Str brief;              // short, for the status line: "WFD"
    Str id;                 // ADIF contest_id and Cabrillo CONTEST
    Str log;                // its logs are data\contests\<log>-<year>.db
    Str prefix;             // of its settings
    Str site, due;          // where the log goes, and when
    Str due_day;            // the day alone, for the contest calendar
    int month, start_hour, end_hour;   // 4th full weekend of the month: Saturday start_hour:00 to Sunday end_hour:59 UTC
    int last_month;         // after this month next year's event is the default
    Str letters;            // class letters
    Str letter;             // the usual one
    bool mx, wsjt;          // section MX exists; FT8 and the like count as digital
    Str class_help, section_help;   // what a wrong class or section is told
    Str cat_label, cat_hint;        // Event settings: the class letter
    int cat_w;
    StrVec cats;
    Str section_hint;
    StrVec powers;          // first word = LOW, HIGH or QRP
    int power_w;
    Str objectives_head;
    std::vector<Objective> objectives;
    std::function<Str(const Objective&)> worth;                       // "(OM 3)"
    std::function<void(Score&, const StrVec& ticked)> finish;         // objectives, bonus and claimed, from the rest
    std::function<Str(const Score&)> score_text;
    std::function<Str(const Str& file)> after_export;

    Str key(const Str& k) const { return prefix + k; }
};
ContestModule fieldday_module(Rules rules);
