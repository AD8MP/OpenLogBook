// The logging window for state QSO parties: the exchange is a county of the state, another state or province, or DX, with a
// report, a serial number or a name as the party asks; QSO points times multipliers; stations on the move count again from
// every county. The contest's own file fills in the rules; everything else is in qsoparty.cpp.
#pragma once
#include "module.h"

struct County { const char* code; const char* name; const char* outline; const char* state = nullptr; };   // "west longitude, latitude"
                                        // in 1/1000 degree; rings end with ; state: only in parties of several states
struct Category { const char* key; const char* text; bool moves; const char* cabrillo; double factor = 1; };   // cabrillo: header lines, separated by |
struct Power { char key; const char* text; const char* cabrillo; double factor = 1; };                         // key: Q, L or H
struct Period { double start, hours; };        // from Saturday 0000Z; Sunday 1400Z is 38
struct Group { Str name; StrVec modes; int points; };                       // modes that count as one, and points per contact
struct PlaceName { Str code, name; };

// group and bands empty: those of the rules
struct Meeting { const char* key; const char* name; int month, week; const char* id; Group group; StrVec bands; };   // one of several events a year

struct Contact {                               // one that counts, for the functions below
    Str call, qth, mine, band, group, mode, country;
    Str cls;                                   // the class they send, where there is one
    char kind = 0;                             // of qth: C county, S state, P province, R other, D DX, G grid square
    int64_t when = 0;
};
struct Station { bool inside = false, moving = false; Str category, at; char power = 0; Str bands = "ALL"; };   // bands: for the header, such as 20M
struct Extra { Str text; double points; };
struct Limit { int64_t last = INT64_MAX; Str note; };   // the last second that counts
using Contacts = std::vector<Contact>;
using Extras = std::vector<Extra>;

struct QsoPartyRules {
    Str title;              // "Michigan QSO Party"
    Str brief;              // short, for the status line: "MiQP"
    Str id;                 // ADIF contest_id and Cabrillo CONTEST
    Str log;                // its logs are data\contests\<log>-<year>.db
    Str prefix;             // of its settings
    Str send;               // what to do with the log: "Upload it at miqp.org"
    Str state, state_name;  // "MI", "Michigan"; in parties of several states each county has its own
    Str unit = "county", units = "counties";
    int month = 1, week = 1;   // the Saturday of the week-th weekend; -1 the last Saturday, -2 the last full weekend
    std::vector<Period> periods;
    int days = 7;           // logs are due so many days after the end; 0: no logs are sent in
    bool due_hour = false;  // at the hour of the end (otherwise only the day is shown)
    StrVec bands;
    StrVec modes;           // offered in the Mode box
    std::vector<Group> groups;
    std::vector<County> counties;
    double inset_above = 0, inset_dlon = 0, inset_dlat = 0;   // an island north of this latitude is drawn moved, in a frame
    std::vector<Category> categories;
    std::vector<Power> powers;                 // empty: part of the category
    // the exchange
    bool rst = true, serial = false, name = false;
    int line_max = 1;                          // so many counties at once from a county line: ADA/BOI
    Str short_code;                            // "IN": INMRN may be typed as MRN
    std::vector<PlaceName> states, provinces;  // empty: the 50 states and DC, 13 provinces and territories. Other states are sections
    std::vector<PlaceName> others;             // such as maritime mobile regions
    StrVec grid_modes, grids_out;              // modes that may send a grid square; the ones that count for stations outside
    // multipliers: which places count for stations inside (C S P R), and how often: once, per M mode, B band, X band and mode
    Str count_in = "CSP";
    char per_in = 'M', per_out = 'M';
    int dx = 1;                                // for stations inside: 0 no, 1 once ("DX"), 2 each country
    int dx_max = 0, max_in = 0;                // at most so many countries, multipliers in all; 0 no limit
    bool own_state = false;                    // a contact with a county also counts for its state
    bool dc_is_md = false;                     // the District of Columbia counts as Maryland
    StrVec with_county;                        // sections that come with any county, and are never sent: EPA, WPA
    StrVec no_mult;                            // places that bring only points
    bool all_work = false;                     // stations outside work each other too, and everything counts for everyone
    bool by_county = false;                    // stations on the move: the score of each county, added
    std::function<Str(const Contact&)> part;   // contacts with another label are scored by themselves, then added
    bool points_alone = false;                 // without multipliers the score is the points
    // only where the party has something special
    std::function<double(const Contact&, const Station&, double)> points;        // changes the points of the group
    std::function<void(const Contact&, const Station&, StrVec&)> mults;          // changes the multipliers of a contact
    std::function<void(const Contacts&, const Station&, Extras&)> more_mults;    // multipliers that are not from one contact
    std::function<void(const Contacts&, const Station&, Extras&)> bonus;         // added after multiplying
    std::function<StrVec(const Station&, const Str&)> header;                    // category lines of the Cabrillo file; mode: CW, SSB, MIXED...
    // contests of a whole country or continent, on the same window: the "counties" are provinces or states
    bool regions = false;                      // county lists from province_list() and state_list(); the map is made from their outlines
    bool others_in = false;                    // the others are inside too, and count for everyone (count_in has R)
    Str others_name;                           // "other countries"
    bool nr_outside = false;                   // stations outside send a number in place of their QTH (serial is true)
    bool once = false;                         // a station counts once per band and mode, wherever it is
    std::map<Str, Str> sent_as;                // place code -> as it is sent and written in the Cabrillo file, where that is not unique
    std::function<Str(const Str& call)> from_call;   // the place, where the callsign tells it for certain; otherwise ""
    Str qth_text;                              // what QTH is, for the messages
    std::map<int, int> dates;                  // year -> 1227: no fixed weekend, only the dates announced (periods count from 0000Z)
    int weekday = 6;                           // the day month and week are about: Saturday; 1 is Monday
    StrVec classes;                            // a class in the exchange, after the report: I, C, S. Yours is the first letter of the category
    std::function<int(const Str& key)> weight; // a multiplier of mults(), such as "School:W1AW", counts so many times
    int weekly = 0;                            // the date of one session, 20240105: again every 7 days, each with its own log (periods from 0000Z)
    bool prefix_sent = false;                  // stations outside send the prefix of their country; kept as DX, shown and written as the prefix
    Str special;                               // what the multipliers of mults() are, for Score details
    bool never_first = false;                  // not on the 1st of the month: a week later
    std::map<Str, Str> also;                   // other ways a place is sent: PEI is PE
    std::function<StrVec(const Str& place)> sections;   // the ARRL/RAC sections of a place, for LOCATION
    StrVec two_radios;                         // categories whose log says which transmitter made each contact
    std::function<Limit(const std::vector<int64_t>& times, const Station&)> limit;   // of the operating time; times in order
    std::vector<Meeting> meetings;             // each has its own log and sets month, week, id, groups, modes and bands
    std::function<Str(const Contacts&)> note;  // more lines for Score details
    // Cabrillo
    bool country_location = false;             // LOCATION of a DX station is its country
    bool vhf_khz = false;                      // 6 and 2 m also in kHz
    bool mode_line = true;                     // CATEGORY-MODE and CATEGORY-BAND
    bool county_location = false;              // LOCATION is the county
    Str digital = "DG";                        // the mode of digital contacts other than RTTY
    Str rtty = "RY";

    Str key(const Str& k) const { return prefix + k; }
};
ContestModule qsoparty_module(QsoPartyRules rules);

// for the bonus functions
enum { ONCE, PER_MODE, PER_BAND_MODE, EVERY };
bool is_station(const Str& call, const Str& station);                                               // W1AW/5, W0MA/M is W0MA
bool on_the_move(const Str& call);                                                                  // ends in /M, /P, /R...
void bonus_stations(const Contacts& v, Extras& out, const StrVec& calls, double pts, int how);
void bonus_activated(const Contacts& v, const Station& s, Extras& out, int min, double pts);        // each county a mobile made so many contacts from
int counties_worked(const Contacts& v);
std::vector<County> province_list();                                                                // for regions
std::vector<County> state_list();                                                                   // with the District of Columbia
