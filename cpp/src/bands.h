// Band plan, modes, signal reports; Maidenhead grid, distance and bearing.
#pragma once
#include "util.h"

struct BandDef { const char* name; double lo, hi; };
extern const std::vector<BandDef> BANDS;
const StrVec& BAND_NAMES();
std::optional<double> band_default_freq(const Str& band);
struct ModePair { Str mode, submode; };
const std::vector<std::pair<Str, ModePair>>& MODE_MAP();
const StrVec& MODES();
Str freq_to_band(const Str& freq_mhz);
Str freq_to_band(double f);
ModePair mode_to_adif(const Str& display_mode);
Str adif_to_display_mode(const Str& mode, const Str& submode);
Str default_rst(const Str& display_mode);
Str rig_mode_to_display(const Str& rig_mode);

// ---------- geo ----------
struct LatLon { double lat = 0, lon = 0; };
std::optional<LatLon> grid_to_latlon(const Str& grid);
// "41.714981, -72.727245" as copied from a map; N/S/E/W letters may follow the numbers instead of signs.
std::optional<LatLon> parse_latlon(const Str& text);
Str latlon_to_grid(double lat, double lon, int precision = 6);
void distance_bearing(double lat1, double lon1, double lat2, double lon2, double& dist_km, double& brg);
constexpr double EARTH_RADIUS_KM = 6371.0;
constexpr double EARTH_CIRCUMFERENCE_KM = 2 * 3.14159265358979323846 * 6371.0;
constexpr double KM_PER_MI = 1.609344;
LatLon destination_point(double lat, double lon, double bearing, double dist_km);
std::vector<LatLon> path_points(double lat, double lon, double bearing, double dist_km, int steps = 128);
struct PathInfo { double dist_km, sp_bearing, lp_bearing, lp_km; };
PathInfo path_info(double my_lat, double my_lon, double lat, double lon);
Str compass(double bearing);
Str fmt_dist(double km, const Str& units = "mi");
Str adif_latlon(const Str& value, bool is_lat);
Str parse_adif_latlon(const Str& text);    // "" if not parseable, else decimal text


// ---------- callsigns, dates and times ----------
Str base_call(const Str& call);   // VE3/W1ABC/P -> W1ABC
Str without_portable(const Str& call);   // W1ABC/P, W1ABC/M -> W1ABC
bool split_prefix(const Str& call, Str& prefix, Str& home);   // a country prefix in front: J6/W1ABC -> J6 and W1ABC
extern const std::set<Str> PORTABLE_SUFFIXES;
bool call_valid(const Str& call);
Str fmt_date(const Str& d);       // 20261222 -> 2026-12-22, 12/22/2026 or 22/12/2026 (View > Date pattern)
Str fmt_stamp(const Str& s);      // "2026-12-22 18:00..." with its date as chosen; anything else as it is
Str date_hint();                  // YYYY-MM-DD, MM/DD/YYYY or DD/MM/YYYY
Str date_example();               // 31 January 2026 in the chosen pattern
Str fmt_time(const Str& t);       // 160500 -> 16:05
Str parse_date(const Str& s);     // YYYYMMDD, YYYY-MM-DD or the chosen pattern -> YYYYMMDD; "" if invalid
// ---------- frequencies as shown (View > Frequency); the log keeps MHz ----------
Str freq_unit();                                      // MHz or kHz
Str freq_text(double mhz);                            // 14.074 -> 14.074.000 or 14074.0, with the decimal places chosen
Str fmt_freq(const Str& mhz);                         // the same for the text the log keeps
Str freq_plain(const Str& mhz);                       // for a spreadsheet: 14.074000, a number
Str freq_typed(const Str& t, const Str& was = "");    // what is typed -> MHz; `was` (MHz) again if it is only shown rounded
Str freq_kept(const Str& mhz);                        // to 1 kHz, or as fine as it is shown
Str freq_whole(const Str& mhz);                       // in the chosen unit, not rounded
Str mhz_text(double mhz);                             // 14.06 -> 14.060, 14.0605 -> 14.0605
// a field of a contact: its title, and its value as shown and as typed
bool is_date_field(const Str& col);
bool is_freq_field(const Str& col);
Str field_label(const Str& col, const Str& label);    // "Freq (MHz)" -> "Freq (kHz)"
Str field_shown(const Str& col, const Str& v);
Str parse_time(const Str& s);
