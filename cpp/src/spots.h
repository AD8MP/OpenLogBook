// DX spotter: live POTA, SOTA, Tiles on the Air and DX cluster spots in their own window.
#pragma once
#include "ui.h"

struct SpotRef { Str type, refs, grid, named; };   // POTA, SOTA, Tiles or WWFF; the references with commas; where that is; "US-1234 Name, US-5678 Name"
struct Spot {
    Str call, name, country, grid;   // the station heard
    Str de, comment;
    Str type;                        // POTA, SOTA, Tiles or DX
    Str ref, place;                  // park(s) / summit / tile, and its name
    std::vector<SpotRef> refs;       // every POTA, SOTA and Tiles reference the report names, not only the type it is listed under
    Str raw_mode, mode;              // as reported / as on the New contact form ("" = not known)
    bool guessed = false;            // nobody named the mode: it was worked out from the frequency
    double mhz = 0;                  // 0 = not reported
    double lat = 0, lon = 0;
    bool has_pos = false, qrt = false;
    int64_t time = 0;                // UTC epoch
    double received = 0;             // when the feed got it
    Str via;                         // where the report came from: Spothole and/or cluster names
};
// Reads the feed's JSON. Returns false if it is not a list of spots.
bool parse_spots(const Str& json, std::vector<Spot>& out);
Str spot_mode(const Str& mode, const Str& comment);
Str us_plan_mode(double mhz);   // what US stations use there: CW, DATA, SSB, FM, FT8 or FT4; "" = not in the table
double spot_dial_freq(double mhz, const Str& mode);   // FT8/FT4 reports -> the band's usual dial frequency
Str spot_freq_text(double mhz);                       // MHz for the Freq box: 14.06 -> 14.060, 14.0605 -> 14.0605

// The spotter on screen: in its own window, or in a grid of the main window.
class App;
struct SpotView {
    virtual ~SpotView() {}
    virtual void units_changed() = 0;   // the frequencies are shown another way
    virtual void front() = 0;
    virtual bool enter(HWND focus) = 0;   // Enter key: true if the list had the focus and took it
    virtual void close_view() {}
};
SpotView* new_spot_window(App* app);
SpotView* new_spot_dock(App* app, ui::Grid* g);
// What else the station is on the air for, from its other spots in the last hour: the references of the other two of
// POTA, SOTA and Tiles. Hidden spots count too. Empty for a plain DX spot.
std::vector<SpotRef> spot_also(const Spot& s);
// The other stations spotted with this one: same band, within about 1 kHz, at the same park, summit, tile or WWFF
// area, within half an hour; newest first. Empty for a plain DX spot.
StrVec spot_together(const Spot& s);
// What one station is spotted for now (last hour, not QRT), for contacts logged from WSJT-X: its newest report for each of
// POTA, SOTA, WWFF and Tiles, from `in` (fetch_spots_of) and the spotter if it is open.
struct SpotFound { SpotRef ref; int64_t time = 0; Str de; };
bool fetch_spots_of(const Str& call, std::vector<Spot>& out);   // asks Spothole about this call only; false = no answer; any thread
std::vector<SpotFound> spots_found(const Str& call, std::vector<Spot> in);
std::vector<Spot> spots_shown();   // the spots in the spotter's list now (empty if the spotter is off)
void open_spot_map(App* app);   // the spots in the spotter's list on a world map (App::spot_map)   // fills g from row 1; deleting it removes the controls
