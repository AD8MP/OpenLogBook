// The position from a GPS receiver on a COM port (Settings > Station).
#pragma once
#include "util.h"
#include <functional>

struct GpsFix { double lat = 0, lon = 0; int satellites = 0; };

Str gps_port();   // "COM5", or empty: no GPS is connected. Goes by what Windows knows about the ports and opens none, so no radio is disturbed
// Listens until there is a position, the mean of a few seconds. Throws a CatError that says what is wrong.
GpsFix read_gps(const Str& port, const std::function<bool()>& cancelled);

// One line of NMEA 0183. GGA gives the position; false for any other line, a damaged one and one without a position.
bool parse_gga(const Str& line, GpsFix& out);
