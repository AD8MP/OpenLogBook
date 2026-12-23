// The logging window for state QSO parties: the exchange is a report and a county of the state, another state or province, or DX;
// QSO points times multipliers, multipliers counted once on each mode; mobiles and rovers count again from every county.
// The contest's own file fills in the Rules; everything else is in qsoparty.cpp.
#pragma once
#include "module.h"

struct County { const char* code; const char* name; const char* outline; };   // "west longitude, latitude" in 1/1000 degree; rings end with ;
struct Category { const char* key; const char* text; bool moves; const char* cabrillo; };   // cabrillo: header lines, separated by |

struct QsoPartyRules {
    Str title;              // "Michigan QSO Party"
    Str brief;              // short, for the status line: "MiQP"
    Str id;                 // ADIF contest_id and Cabrillo CONTEST
    Str log;                // its logs are data\contests\<log>-<year>.db
    Str prefix;             // of its settings
    Str site;               // where the log goes
    Str state, state_name;  // "MI", "Michigan"
    int month, week;        // the Saturday of the week-th full weekend
    int start_hour, hours;  // from start_hour:00 UTC, for so many hours
    int last_month;         // after this month next year's event is the default
    int days;               // logs are due so many days after the end
    StrVec bands;
    std::vector<County> counties;
    double inset_above = 0, inset_dlon = 0, inset_dlat = 0;   // an island north of this latitude is drawn moved, in a frame
    std::vector<Category> categories;

    Str key(const Str& k) const { return prefix + k; }
};
ContestModule qsoparty_module(QsoPartyRules rules);
