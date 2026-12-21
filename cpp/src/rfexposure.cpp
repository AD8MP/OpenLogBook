// Tools > RF Exposure: the FCC station evaluation (47 CFR 1.1307(b), 1.1310, 97.13(c)), worked the way the ARRL RF
// Exposure Calculator does it (FCC OET Bulletin 65 and its Supplement B). Each antenna of the station keeps its model,
// feed line, the bands it is used on (power, mode, time on and off) and its spot, picked on a USGS aerial photo; the
// window shows the compliance distances as you type, and File > Make FCC report writes the whole station to a PDF with
// the formulas (as letters, then with the numbers), the antenna details and a map of each antenna with the distances.
#include "app.h"
#include "net.h"
#include "paintbox.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <fstream>
#include <filesystem>
#include <shlwapi.h>
#include <shellapi.h>
#include <shlobj.h>

using namespace ui;
using namespace Gdiplus;

namespace {
const double PI = 3.1415926;   // as in the ARRL calculator, so the answers match it

// ---------- what the ARRL calculator asks for ----------
struct RfMode { const char* name; const char* short_name; double duty; };
const RfMode RF_MODES[] = {
    {"Conversational SSB, no speech processing (20%)", "SSB", 0.20},
    {"Conversational SSB, heavy speech processing (50%)", "SSB processed", 0.50},
    {"Conversational CW (40%)", "CW", 0.40},
    {"FM (100%)", "FM", 1.0},
    {"AM (100%)", "AM", 1.0},
    {"FSK / RTTY (100%)", "RTTY", 1.0},
    {"AFSK SSB: FT8, FT4, PSK and other digital modes (100%)", "Digital", 1.0},
    {"Carrier always on, e.g. tuning up (100%)", "Carrier", 1.0},
    {"Other or unknown: worst case (100%)", "Worst case", 1.0},
};
const int N_MODES = sizeof RF_MODES / sizeof RF_MODES[0];

// The frequency in each US band that needs the largest distance: the top of the band below 300 MHz (the limit falls
// as the frequency rises), the bottom from 300 MHz up (it rises).
struct BandF { const char* band; double mhz; };
const BandF BANDF[] = {{"160m", 2.0},   {"80m", 4.0},   {"60m", 5.405}, {"40m", 7.3},     {"30m", 10.15},  {"20m", 14.35},
                       {"17m", 18.168}, {"15m", 21.45}, {"12m", 24.99}, {"10m", 29.7},    {"6m", 54.0},    {"2m", 148.0},
                       {"1.25m", 225.0}, {"70cm", 420.0}, {"33cm", 902.0}, {"23cm", 1240.0}};
double band_mhz(const Str& b) {
    for (auto& x : BANDF) if (b == x.band) return x.mhz;
    return 14.35;
}
int band_order(const Str& b) {
    for (size_t i = 0; i < sizeof BANDF / sizeof BANDF[0]; i++) if (b == BANDF[i].band) return (int)i;
    return 99;
}

// Feed line loss when matched, dB per 100 ft = a * sqrt(MHz) + b * MHz (fitted to the makers' tables).
struct Cable { const char* name; double a, b; };
const Cable CABLES[] = {
    {"None / not counted (worst case)", 0, 0},
    {"RG-58A/U", 0.42, 0.0035},
    {"RG-8X (mini-8)", 0.32, 0.0025},
    {"RG-213 / RG-8", 0.18, 0.0028},
    {"LMR-240", 0.24, 0.0013},
    {"LMR-400 / RG-8 low loss (9913)", 0.12, 0.0008},
    {"LMR-600", 0.075, 0.0006},
    {"RG-6 (75 ohm)", 0.19, 0.0008},
    {"RG-174", 0.9, 0.008},
    {"1/2 in. hardline (LDF4-50A)", 0.064, 0.0002},
    {"7/8 in. hardline (LDF5-50A)", 0.035, 0.00015},
    {"450 ohm window line / ladder line", 0.025, 0.0005},
    {"300 ohm twin lead", 0.07, 0.001},
};
const int N_CABLES = sizeof CABLES / sizeof CABLES[0];
double cable_loss_db(const Str& name, double mhz, double feet) {
    for (auto& c : CABLES)
        if (name == c.name) return (c.a * std::sqrt(mhz) + c.b * mhz) * feet / 100.0;
    return 0;
}

// ---------- the antennas to start from ----------
// Gains are free-space dBi (the ground is counted by "Include ground reflection"): the makers' figures where they
// publish them, the usual textbook figure otherwise. Length is the longest size in feet (0: a half wave on the lowest
// band). All of it can be changed for your own antenna.
struct CatAnt { const char* name; const char* type; const char* gains; double len; };
#define HF_ALL "160m,80m,60m,40m,30m,20m,17m,15m,12m,10m"
const CatAnt CATALOG[] = {
    // wire antennas
    {"Half-wave dipole (single band)", "Wire dipole", "all=2.15:" HF_ALL ",6m", 0},
    {"Inverted-V dipole", "Wire dipole, inverted V", "all=1.5:" HF_ALL ",6m", 0},
    {"Fan dipole (multiband)", "Wire dipole, several bands", "all=2.15:80m,40m,20m,15m,10m", 0},
    {"Off-center-fed dipole (OCF / Windom) 80-10 m", "Wire dipole, off-center fed", "80m=2.15,40m=3.0,20m=4.0,17m=4.5,15m=5.0,12m=5.5,10m=6.0", 133},
    {"Off-center-fed dipole (OCF) 40-10 m", "Wire dipole, off-center fed", "40m=2.15,20m=3.0,17m=3.5,15m=4.0,12m=4.5,10m=5.0", 67},
    {"Carolina Windom 80", "Wire dipole, off-center fed with vertical radiator", "80m=2.15,40m=3.0,20m=4.0,17m=4.5,15m=5.0,12m=5.5,10m=6.0", 133},
    {"G5RV (102 ft)", "Wire doublet, 80-10 m", "80m=2.15,40m=3.0,30m=4.0,20m=5.0,17m=5.5,15m=6.0,12m=6.5,10m=7.0", 102},
    {"G5RV Jr. (51 ft)", "Wire doublet, 40-10 m", "40m=2.15,30m=2.5,20m=3.0,17m=4.0,15m=4.5,12m=5.0,10m=5.5", 51},
    {"ZS6BKW (93 ft)", "Wire doublet, 80-10 m", "80m=2.15,40m=3.0,20m=5.0,17m=5.5,15m=6.0,12m=6.5,10m=7.0", 93},
    {"Doublet with ladder line (88 ft)", "Wire doublet with tuner", "80m=2.15,40m=3.0,30m=4.0,20m=5.0,17m=5.5,15m=6.0,12m=6.5,10m=7.0", 88},
    {"End-fed half-wave (EFHW) 80-10 m", "Wire, end-fed half wave", "80m=2.15,40m=3.5,20m=4.5,17m=5.0,15m=5.5,12m=6.0,10m=6.5", 130},
    {"End-fed half-wave (EFHW) 40-10 m", "Wire, end-fed half wave", "40m=2.15,20m=3.5,17m=4.0,15m=4.5,12m=5.0,10m=5.5", 65},
    {"Random wire with 9:1 unun", "Wire, end-fed random length", "all=2.15:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 53},
    {"Long wire (one wavelength or more)", "Wire, long wire", "all=4.0:80m,40m,30m,20m,17m,15m,12m,10m", 0},
    {"Horizontal loop, full wave 80 m (sky loop)", "Wire loop, horizontal", "80m=3.5,60m=4.0,40m=5.0,30m=5.5,20m=6.5,17m=6.5,15m=7.0,12m=7.5,10m=8.0", 272},
    {"Delta loop, full wave (single band)", "Wire loop, delta", "all=3.0:80m,40m,30m,20m,17m,15m,12m,10m", 0},
    {"Small transmitting magnetic loop", "Small loop", "80m=-8.0,60m=-6.0,40m=-4.0,30m=-3.0,20m=-1.5,17m=-1.0,15m=-0.5,12m=0,10m=0", 4},
    // verticals
    {"Quarter-wave vertical (ground mounted, radials)", "Vertical, quarter wave", "all=2.15:" HF_ALL ",6m", 0},
    {"Quarter-wave ground plane (elevated radials)", "Vertical, quarter wave ground plane", "all=2.15:" HF_ALL ",6m,2m,70cm", 0},
    {"Hustler 4BTV", "Vertical, trapped 40-10 m", "all=2.15:40m,20m,15m,10m", 21},
    {"Hustler 5BTV", "Vertical, trapped 80-10 m", "all=2.15:80m,40m,20m,15m,10m", 25},
    {"Hustler 6BTV", "Vertical, trapped 80-10 m", "all=2.15:80m,40m,30m,20m,15m,10m", 24},
    {"Butternut HF6V", "Vertical, 80-10 m", "all=2.15:80m,40m,30m,20m,15m,10m", 26},
    {"Butternut HF9V", "Vertical, 80-6 m", "all=2.15:80m,40m,30m,20m,17m,15m,12m,10m,6m", 26},
    {"Cushcraft R-8 / R-9", "Vertical dipole, no radials", "all=2.15:80m,40m,30m,20m,17m,15m,12m,10m,6m", 29},
    {"Hy-Gain AV-640", "Vertical dipole, no radials", "all=2.15:40m,30m,20m,17m,15m,12m,10m,6m", 26},
    {"Hy-Gain AV-680", "Vertical dipole, no radials", "all=2.15:80m,40m,30m,20m,17m,15m,12m,10m,6m", 26},
    {"43 ft vertical (DX Engineering, Zero-Five and others)", "Vertical, 43 ft with tuner or unun",
     "160m=0,80m=1.0,60m=1.5,40m=2.15,30m=3.0,20m=4.0,17m=3.0,15m=2.5,12m=2.5,10m=2.5,6m=2.5", 43},
    {"GAP Titan DX", "Vertical, 80-10 m", "all=2.15:80m,40m,20m,17m,15m,12m,10m", 25},
    {"SteppIR BigIR vertical", "Vertical, motor-tuned", "all=2.15:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 32},
    {"Comet CHA-250B", "Vertical, broadband", "all=0:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 23},
    // Rybakov: a non-resonant vertical fed through a 4:1 unun at its base, with radials, used with a tuner. No maker
    // publishes a gain; these are the usual modeled figures for a vertical of that height on each band.
    {"Rybakov 806 (25 ft vertical, 4:1 unun)", "Vertical, non-resonant, 4:1 unun and tuner",
     "80m=-3.0,60m=-1.5,40m=0,30m=1.0,20m=2.15,17m=2.5,15m=3.0,12m=3.0,10m=3.0,6m=2.15", 25},
    {"Rybakov (33 ft vertical, 4:1 unun)", "Vertical, non-resonant, 4:1 unun and tuner",
     "160m=-4.0,80m=-1.5,60m=-0.5,40m=1.0,30m=2.15,20m=2.5,17m=3.0,15m=2.5,12m=2.5,10m=3.0,6m=2.15", 33},
    // portable and mobile
    {"Hamstick (mobile, single band)", "Mobile whip, loaded", "all=0:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 7},
    {"Screwdriver mobile (Tarheel, Scorpion)", "Mobile whip, motor-tuned", "all=0:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 9},
    {"Buddipole (dipole)", "Portable dipole", "all=2.15:40m,30m,20m,17m,15m,12m,10m,6m,2m", 16},
    {"Chameleon MPAS / portable vertical", "Portable vertical", "all=2.15:80m,60m,40m,30m,20m,17m,15m,12m,10m,6m", 17},
    {"Wolf River Coils / tripod vertical", "Portable vertical, loaded", "all=0:80m,40m,30m,20m,17m,15m,12m,10m", 17},
    // HF beams
    {"Rotary dipole (Cushcraft D3W / D4)", "Rotary dipole", "all=2.15:40m,30m,20m,17m,15m,12m,10m", 36},
    {"Hex beam (Broadband Hexbeam / K4KIO)", "Hex beam, 2 elements", "20m=6.0,17m=6.0,15m=6.0,12m=6.0,10m=6.0,6m=6.5", 22},
    {"Moxon rectangle (single band)", "Moxon, 2 elements", "all=5.9:40m,30m,20m,17m,15m,12m,10m,6m", 0},
    {"2-element Yagi", "Yagi, 2 elements", "all=6.3:40m,20m,17m,15m,12m,10m,6m,2m,70cm", 0},
    {"3-element Yagi", "Yagi, 3 elements", "all=8.0:20m,17m,15m,12m,10m,6m,2m,70cm", 0},
    {"4-element Yagi", "Yagi, 4 elements", "all=8.9:20m,15m,10m,6m,2m,70cm", 0},
    {"5-element Yagi", "Yagi, 5 elements", "all=10.3:15m,10m,6m,2m,70cm", 0},
    {"Hy-Gain TH3-Mk4", "Yagi, tribander 3 elements", "20m=8.0,15m=8.0,10m=8.0", 27},
    {"Hy-Gain TH-7DX", "Yagi, tribander 7 elements", "20m=8.5,15m=9.0,10m=9.5", 31},
    {"Hy-Gain TH-11DX", "Yagi, 5-band 11 elements", "20m=8.5,17m=8.5,15m=9.0,12m=9.0,10m=9.5", 37},
    {"Cushcraft A3S", "Yagi, tribander 3 elements", "20m=8.0,15m=8.0,10m=8.0", 27},
    {"Cushcraft A3WS (12 / 17 m)", "Yagi, 3 elements", "17m=7.5,12m=7.5", 24},
    {"Cushcraft MA5B mini-beam", "Yagi, 5-band mini-beam", "20m=4.5,17m=4.5,15m=6.5,12m=4.5,10m=7.0", 16},
    {"Cushcraft XM240 (40 m, 2 elements)", "Yagi, 2 elements", "40m=6.3", 43},
    {"Mosley TA-33", "Yagi, tribander 3 elements", "20m=8.0,15m=8.0,10m=8.0", 28},
    {"SteppIR 2-element Yagi", "Yagi, motor-tuned 2 elements", "20m=6.3,17m=6.3,15m=6.3,12m=6.3,10m=6.3,6m=6.3", 36},
    {"SteppIR 3-element Yagi", "Yagi, motor-tuned 3 elements", "20m=8.5,17m=8.6,15m=8.7,12m=8.8,10m=8.9,6m=9.0", 36},
    {"SteppIR DB18E (4 elements)", "Yagi, motor-tuned 4 elements", "40m=6.3,30m=6.3,20m=9.0,17m=9.2,15m=9.4,12m=9.6,10m=9.8,6m=10.5", 36},
    {"Spiderbeam (5 bands)", "Yagi, 5-band fiberglass", "20m=7.5,17m=7.5,15m=8.0,12m=8.0,10m=8.5", 24},
    {"Cubical quad, 2 elements", "Quad, 2 elements", "all=7.2:20m,17m,15m,12m,10m,6m,2m", 0},
    {"Cubical quad, 3 elements", "Quad, 3 elements", "all=9.0:20m,17m,15m,12m,10m,6m,2m", 0},
    {"HF log-periodic (Tennadyne T-8 and similar)", "Log-periodic", "20m=6.5,17m=6.5,15m=6.5,12m=6.5,10m=6.5", 30},
    // 6 m
    {"6 m halo (mobile / portable)", "Halo, horizontal loop", "6m=0", 3},
    {"6 m 3-element Yagi", "Yagi, 3 elements", "6m=8.0", 10},
    {"6 m 5-element Yagi", "Yagi, 5 elements", "6m=10.3", 10},
    // VHF / UHF
    {"Handheld rubber duck (2 m / 70 cm)", "Handheld, helical whip (less than 20 cm from you: see the note)", "2m=0,70cm=0", 0.6},
    {"Quarter-wave whip, mobile (2 m / 70 cm)", "Mobile whip, quarter wave", "2m=2.15,70cm=2.15", 1.6},
    {"5/8-wave whip, mobile (2 m)", "Mobile whip, 5/8 wave", "2m=5.15", 4},
    {"Comet CA-2x4SR (mobile)", "Mobile whip, dual band", "2m=2.15,70cm=3.8", 3.3},
    {"Diamond NR770HB (mobile)", "Mobile whip, dual band", "2m=3.5,70cm=6.0", 3.4},
    {"Diamond X30", "Vertical collinear, dual band", "2m=3.0,70cm=5.5", 4.5},
    {"Diamond X50 / Comet GP-3", "Vertical collinear, dual band", "2m=4.5,70cm=7.2", 5.6},
    {"Diamond X200 / Comet GP-6", "Vertical collinear, dual band", "2m=6.0,70cm=8.0", 8.3},
    {"Diamond X300", "Vertical collinear, dual band", "2m=6.5,70cm=9.0", 10.2},
    {"Diamond X510 / Comet GP-9", "Vertical collinear, dual band", "2m=8.3,70cm=11.7", 17.2},
    {"Diamond X7000 (2 m / 70 cm / 23 cm)", "Vertical collinear, triband", "2m=8.3,70cm=11.7,23cm=13.7", 16.9},
    {"Diamond V2000A (6 m / 2 m / 70 cm)", "Vertical collinear, triband", "6m=2.15,2m=6.2,70cm=8.4", 8.4},
    {"Comet GP-15 (6 m / 2 m / 70 cm)", "Vertical collinear, triband", "6m=3.0,2m=6.2,70cm=8.6", 7.9},
    {"J-pole / Slim Jim (2 m)", "Vertical, end-fed half wave", "2m=2.15", 5},
    {"Dual-band J-pole (Ed Fong DBJ-2 and similar)", "Vertical, end-fed half wave, dual band", "2m=2.15,70cm=2.15", 5},
    {"Cushcraft Ringo Ranger ARX-2B", "Vertical, 5/8 wave stacked", "2m=6.0", 11},
    {"Discone (Diamond D130 and similar)", "Discone, broadband", "6m=0,2m=2.15,1.25m=2.15,70cm=2.15", 6},
    {"Arrow II handheld satellite Yagi", "Yagi, 3 el. 2 m / 7 el. 70 cm", "2m=7.0,70cm=10.0", 3},
    {"2 m 3-element Yagi", "Yagi, 3 elements", "2m=8.0", 3},
    {"2 m 5-element Yagi", "Yagi, 5 elements", "2m=10.3", 6},
    {"2 m 11-element Yagi", "Yagi, 11 elements", "2m=13.0", 15},
    {"70 cm 11-element Yagi", "Yagi, 11 elements", "70cm=13.5", 6},
    {"Dual-band log-periodic (Elk 2 m / 70 cm)", "Log-periodic, dual band", "2m=5.0,70cm=7.5", 3},
    {"23 cm loop Yagi", "Loop Yagi", "23cm=18.0", 6},
    // anything else
    {"Isotropic (gain unknown: enter it)", "Other", "all=0:" HF_ALL ",6m,2m,1.25m,70cm,33cm,23cm", 0},
};
const int N_CATALOG = sizeof CATALOG / sizeof CATALOG[0];

std::map<Str, double> catalog_gains(const CatAnt& c) {
    std::map<Str, double> out;
    Str g = c.gains;
    if (g.rfind("all=", 0) == 0) {
        size_t colon = g.find(':');
        double v = u::to_double(g.substr(4, colon - 4)).value_or(0);
        for (auto& b : u::split(g.substr(colon + 1), ',', true)) out[b] = v;
    } else {
        for (auto& p : u::split(g, ',', true)) {
            size_t e = p.find('=');
            if (e != Str::npos) out[p.substr(0, e)] = u::to_double(p.substr(e + 1)).value_or(0);
        }
    }
    return out;
}
const CatAnt* find_cat(const Str& name) {
    for (auto& c : CATALOG) if (name == c.name) return &c;
    return nullptr;
}

// ---------- the station ----------
struct BandUse {
    Str band;
    double mhz = 14.35, watts = 100, gain = 2.15;
    int mode = 0, tx = 5, rx = 10;   // ARRL's defaults: SSB, 5 minutes on and 10 off
    bool on = true;
};
struct Ant {
    Str name, model, type;
    double height = 30, length = 0, coax_ft = 50, public_ft = 0, house_ft = 0, lat = 0, lon = 0;
    Str coax = "RG-213 / RG-8";
    bool ground = true, placed = false;
    std::vector<BandUse> bands;
};

double half_wave_ft(double mhz) { return 468.0 / mhz; }
double ant_length(const Ant& a) {
    if (a.length > 0) return a.length;
    double lo = 0;
    for (auto& b : a.bands) if (b.on && (lo == 0 || b.mhz < lo)) lo = b.mhz;
    return lo > 0 ? half_wave_ft(lo) : 0;
}

void apply_model(Ant& a, const CatAnt& c, double watts) {
    std::map<Str, BandUse> old;
    for (auto& b : a.bands) old[b.band] = b;
    a.model = c.name;
    a.type = c.type;
    a.length = c.len;
    a.bands.clear();
    for (auto& [band, g] : catalog_gains(c)) {
        BandUse b;
        auto o = old.find(band);
        if (o != old.end()) b = o->second;
        else {
            b.band = band;
            b.mhz = band_mhz(band);
            b.watts = watts;
        }
        b.on = true;   // a new model: every band it has, untick the ones not used
        b.gain = g;
        a.bands.push_back(b);
    }
    std::sort(a.bands.begin(), a.bands.end(), [](const BandUse& x, const BandUse& y) { return band_order(x.band) < band_order(y.band); });
    bool any = false;
    for (auto& b : a.bands) any = any || b.on;
    if (!any) for (auto& b : a.bands) b.on = true;
}

Json to_json(const std::vector<Ant>& ants) {
    Json j = Json::object(), arr = Json::array();
    for (auto& a : ants) {
        Json o = Json::object();
        o["name"] = a.name; o["model"] = a.model; o["type"] = a.type; o["coax"] = a.coax;
        o["height"] = a.height; o["length"] = a.length; o["coax_ft"] = a.coax_ft; o["public_ft"] = a.public_ft;
        o["house_ft"] = a.house_ft; o["lat"] = a.lat; o["lon"] = a.lon; o["ground"] = a.ground; o["placed"] = a.placed;
        Json bs = Json::array();
        for (auto& b : a.bands) {
            Json x = Json::object();
            x["band"] = b.band; x["mhz"] = b.mhz; x["watts"] = b.watts; x["gain"] = b.gain;
            x["mode"] = b.mode; x["tx"] = b.tx; x["rx"] = b.rx; x["on"] = b.on;
            bs.push(x);
        }
        o["bands"] = bs;
        arr.push(o);
    }
    j["ants"] = arr;
    return j;
}
std::vector<Ant> from_json(const Str& text) {
    std::vector<Ant> out;
    bool ok = false;
    Json j = Json::parse(text, &ok);
    if (!ok) return out;
    for (auto& o : j["ants"].a) {
        Ant a;
        a.name = o["name"].str(); a.model = o["model"].str(); a.type = o["type"].str(); a.coax = o["coax"].str(a.coax);
        a.height = o["height"].num(30); a.length = o["length"].num(0); a.coax_ft = o["coax_ft"].num(50);
        a.public_ft = o["public_ft"].num(0); a.house_ft = o["house_ft"].num(0); a.lat = o["lat"].num(0); a.lon = o["lon"].num(0);
        a.ground = o["ground"].t != Json::Bool || o["ground"].b;
        a.placed = o["placed"].t == Json::Bool && o["placed"].b;
        for (auto& x : o["bands"].a) {
            BandUse b;
            b.band = x["band"].str(); b.mhz = x["mhz"].num(band_mhz(b.band)); b.watts = x["watts"].num(100); b.gain = x["gain"].num(0);
            b.mode = std::clamp((int)x["mode"].num(0), 0, N_MODES - 1);
            b.tx = std::clamp((int)x["tx"].num(5), 1, 30);
            b.rx = std::clamp((int)x["rx"].num(10), 0, 30);
            b.on = x["on"].t != Json::Bool || x["on"].b;
            a.bands.push_back(b);
        }
        out.push_back(a);
    }
    return out;
}

// ---------- the calculation (ARRL RF Exposure Calculator, OET Bulletin 65) ----------
double time_avg(int tx, int rx, int interval) {   // share of the averaging time spent transmitting
    int cycle = tx + rx;
    int remainder = interval % cycle;
    int complete = (interval / cycle) * tx;
    if (tx >= interval) return 1.0;
    if (cycle >= interval) return (double)tx / interval;
    if (tx > remainder) return (double)(complete + remainder) / interval;
    return (double)(complete + tx) / interval;
}
struct Limits { double c = 0, u = 0; Str cf, uf; };   // mW/cm2, and how each was worked out
Limits limits(double f) {
    Limits l;
    if (f < 1.34) { l.c = l.u = 100; l.cf = l.uf = "100"; }
    else if (f < 3) { l.c = 100; l.cf = "100"; l.u = 180 / (f * f); l.uf = "180 / f\xC2\xB2"; }
    else if (f < 30) { l.c = 900 / (f * f); l.cf = "900 / f\xC2\xB2"; l.u = 180 / (f * f); l.uf = "180 / f\xC2\xB2"; }
    else if (f < 300) { l.c = 1.0; l.u = 0.2; l.cf = "1.0"; l.uf = "0.2"; }
    else if (f < 1500) { l.c = f / 300; l.u = f / 1500; l.cf = "f / 300"; l.uf = "f / 1500"; }
    else if (f < 100000) { l.c = 5; l.u = 1; l.cf = "5"; l.uf = "1"; }
    return l;
}
// 47 CFR 1.1307(b)(3)(i)(C): no evaluation needed when the ERP (watts) is at most this at R metres from the antenna
double exempt_erp(double f, double r, Str* how = nullptr) {
    Str h; double v;
    if (f < 1.34) { v = 1920 * r * r; h = "1,920 R\xC2\xB2"; }
    else if (f < 30) { v = 3450 * r * r / (f * f); h = "3,450 R\xC2\xB2 / f\xC2\xB2"; }
    else if (f < 300) { v = 3.83 * r * r; h = "3.83 R\xC2\xB2"; }
    else if (f < 1500) { v = 0.0128 * r * r * f; h = "0.0128 R\xC2\xB2 f"; }
    else { v = 19.2 * r * r; h = "19.2 R\xC2\xB2"; }
    if (how) *how = h;
    return v;
}
struct Result {
    bool valid = false;
    double loss_db = 0, f_ground = 0.64, duty = 0.2, tc = 1, tu = 1;
    double pc = 0, pu = 0;            // average watts at the antenna, 6 and 30 minutes
    double eirp_c = 0, eirp_u = 0;    // mW
    Limits lim;
    double rc_cm = 0, ru_cm = 0;
    double erp_w = 0, exempt_w = 0, r_m = 0;
    bool exempt_applies = false, exempt = false;
    bool ok_public = true, ok_house = true, public_known = false, house_known = false;
};
Result calc(const Ant& a, const BandUse& b) {
    Result r;
    if (b.mhz <= 0 || b.mhz >= 100000 || b.watts < 0) return r;
    r.valid = true;
    r.loss_db = cable_loss_db(a.coax, b.mhz, a.coax_ft);
    r.f_ground = a.ground ? 0.64 : 0.25;
    r.duty = RF_MODES[b.mode].duty;
    r.tc = time_avg(b.tx, b.rx, 6);
    r.tu = time_avg(b.tx, b.rx, 30);
    double at_ant = b.watts * std::pow(10.0, -r.loss_db / 10);
    r.pc = at_ant * r.duty * r.tc;
    r.pu = at_ant * r.duty * r.tu;
    r.eirp_c = 1000.0 * r.pc * std::pow(10.0, b.gain / 10);
    r.eirp_u = 1000.0 * r.pu * std::pow(10.0, b.gain / 10);
    r.lim = limits(b.mhz);
    r.rc_cm = std::sqrt(r.f_ground * r.eirp_c / (r.lim.c * PI));
    r.ru_cm = std::sqrt(r.f_ground * r.eirp_u / (r.lim.u * PI));
    r.erp_w = r.eirp_u / 1000.0 / 1.64;
    if (a.public_ft > 0) {
        r.public_known = true;
        r.r_m = a.public_ft * 0.3048;
        r.exempt_w = exempt_erp(b.mhz, r.r_m);
        r.exempt_applies = r.r_m >= (299.792458 / b.mhz) / (2 * PI);   // only from lambda / 2 pi out
        r.exempt = r.exempt_applies && r.erp_w <= r.exempt_w;
        r.ok_public = r.ru_cm / 30.48 <= a.public_ft;
    }
    if (a.house_ft > 0) {
        r.house_known = true;
        r.ok_house = r.rc_cm / 30.48 <= a.house_ft;
    }
    return r;
}
Str ftxt(double v, int d) { return u::fmt("%.*f", d, v); }
Str fnum(double v) {   // 3 significant figures, commas past 1,000
    if (v >= 1000) return u::commas((long long)std::llround(v));
    if (v >= 100) return u::fmt("%.0f", v);
    if (v >= 10) return u::fmt("%.1f", v);
    if (v >= 1) return u::fmt("%.2f", v);
    if (v == 0) return "0";
    return u::fmt("%.3f", v);
}
Str verdict(const Result& r) {
    if (!r.valid) return "Check the numbers";
    if (r.public_known && !r.ok_public) return "TOO CLOSE: public";
    if (r.house_known && !r.ok_house) return "TOO CLOSE: household";
    if (!r.public_known) return "Enter the public distance";
    return r.exempt ? "Complies (exempt)" : "Complies";
}

// ---------- the map ----------
const double EARTH_R = 6378137.0;
void to_merc(double lat, double lon, double& x, double& y) {
    x = EARTH_R * lon * PI / 180;
    y = EARTH_R * std::log(std::tan(PI / 4 + lat * PI / 360));
}
void from_merc(double x, double y, double& lat, double& lon) {
    lon = x / EARTH_R * 180 / PI;
    lat = (2 * std::atan(std::exp(y / EARTH_R)) - PI / 2) * 180 / PI;
}
std::unique_ptr<Bitmap> decode_jpeg(const Str& bytes) {
    IStream* s = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!s) return nullptr;
    std::unique_ptr<Bitmap> b(Bitmap::FromStream(s));
    s->Release();
    if (!b || b->GetLastStatus() != Ok) return nullptr;
    return b;
}
// Aerial photos, square and `feet` across, centred on lat/lon, as JPEG bytes: Esri World Imagery (worldwide, about
// 0.3 m) built from its map tiles, or the USGS NAIP photo (USA only, public domain). The one asked for is tried
// first, then the other.
struct Photo { Str jpeg, source; };
const char* ESRI_CREDIT = "Esri World Imagery (Esri, Maxar, Earthstar Geographics, and the GIS User Community)";
const char* USGS_CREDIT = "U.S. Geological Survey, The National Map (NAIP imagery), public domain";
// A photo of one flat colour: the service has no imagery there (USGS sends black outside the USA).
bool blank_photo(const Str& jpeg) {
    auto bm = decode_jpeg(jpeg);
    if (!bm) return true;
    int w = (int)bm->GetWidth(), h = (int)bm->GetHeight(), lo = 255, hi = 0;
    for (int y = 1; y < 20; y++)
        for (int x = 1; x < 20; x++) {
            Color c;
            bm->GetPixel(x * w / 20, y * h / 20, &c);
            int l = (c.GetR() * 3 + c.GetG() * 6 + c.GetB()) / 10;
            lo = std::min(lo, l); hi = std::max(hi, l);
        }
    return hi - lo < 10;
}
Str usgs_photo(double lat, double lon, double feet, int px) {
    double x, y;
    to_merc(lat, lon, x, y);
    double h = feet * 0.3048 / 2 / std::cos(lat * PI / 180);
    Str bbox = u::fmt("%.2f,%.2f,%.2f,%.2f", x - h, y - h, x + h, y + h);
    const char* urls[] = {
        "https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPPlus/ImageServer/exportImage?bbox=%s&bboxSR=3857&imageSR=3857&size=%d,%d&format=jpg&f=image",
        "https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer/export?bbox=%s&bboxSR=3857&imageSR=3857&size=%d,%d&format=jpg&f=image"};
    Str err;
    for (auto* f : urls) {
        auto r = http_get(u::fmt(f, bbox.c_str(), px, px), 45000);
        if (r.ok() && r.body.size() > 1000 && (unsigned char)r.body[0] == 0xFF && (unsigned char)r.body[1] == 0xD8) {
            if (!blank_photo(r.body)) return r.body;
            err = "USGS has no photo here (USA only)";
            continue;
        }
        err = r.error.empty() ? "the USGS photo service answered " + std::to_string(r.status) : r.error;
    }
    throw std::runtime_error(err);
}
bool jpeg_clsid(CLSID& out) {
    UINT n = 0, sz = 0;
    GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<BYTE> buf(sz);
    auto* enc = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, sz, enc);
    for (UINT i = 0; i < n; i++)
        if (wcscmp(enc[i].MimeType, L"image/jpeg") == 0) { out = enc[i].Clsid; return true; }
    return false;
}
Str esri_photo(double lat, double lon, double feet, int px) {
    const double world = 2 * 3.14159265358979 * EARTH_R;
    double cx, cy;
    to_merc(lat, lon, cx, cy);
    double half = feet * 0.3048 / 2 / std::cos(lat * PI / 180), W = 2 * half;
    for (int z = 19; z >= 3; z--) {
        double tile = world / (1 << z);   // metres per tile
        int x0 = (int)std::floor((cx - half + world / 2) / tile), x1 = (int)std::floor((cx + half + world / 2) / tile);
        int y0 = (int)std::floor((world / 2 - (cy + half)) / tile), y1 = (int)std::floor((world / 2 - (cy - half)) / tile);
        if (x1 - x0 >= 6 || y1 - y0 >= 6) continue;   // too many tiles: a level with bigger ones
        Bitmap out(px, px, PixelFormat24bppRGB);
        int total = 0, missing = 0;
        {
            Graphics g(&out);
            g.Clear(Color(255, 0xd0, 0xd0, 0xd0));
            g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(PixelOffsetModeHalf);
            ImageAttributes ia;
            ia.SetWrapMode(WrapModeTileFlipXY);
            for (int ty = y0; ty <= y1; ty++)
                for (int tx = x0; tx <= x1; tx++) {
                    auto r = http_get(u::fmt("https://services.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/%d/%d/%d", z, ty, tx), 30000);
                    if (!r.ok()) throw std::runtime_error(r.error.empty() ? "the Esri photo service answered " + std::to_string(r.status) : r.error);
                    total++;
                    if (r.body.size() < 3000) { missing++; continue; }   // "Map data not yet available" at this zoom
                    auto t = decode_jpeg(r.body);
                    if (!t) { missing++; continue; }
                    double left = ((tx * tile - world / 2) - (cx - half)) / W * px;
                    double top = ((cy + half) - (world / 2 - ty * tile)) / W * px;
                    double size = tile / W * px;
                    g.DrawImage(t.get(), RectF((REAL)left, (REAL)top, (REAL)size, (REAL)size), 0, 0, (REAL)t->GetWidth(), (REAL)t->GetHeight(), UnitPixel, &ia);
                }
        }
        if (missing * 2 > total) continue;   // not this close here: one level out
        CLSID clsid;
        if (!jpeg_clsid(clsid)) throw std::runtime_error("no JPEG encoder");
        IStream* st = nullptr;
        if (CreateStreamOnHGlobal(nullptr, TRUE, &st) != S_OK) throw std::runtime_error("out of memory");
        EncoderParameters ep;
        ULONG q = 88;
        ep.Count = 1;
        ep.Parameter[0].Guid = EncoderQuality;
        ep.Parameter[0].Type = EncoderParameterValueTypeLong;
        ep.Parameter[0].NumberOfValues = 1;
        ep.Parameter[0].Value = &q;
        Str jpg;
        if (out.Save(st, &clsid, &ep) == Ok) {
            STATSTG ss{};
            st->Stat(&ss, STATFLAG_NONAME);
            jpg.resize((size_t)ss.cbSize.QuadPart);
            LARGE_INTEGER zero{};
            st->Seek(zero, STREAM_SEEK_SET, nullptr);
            ULONG got = 0;
            st->Read(&jpg[0], (ULONG)jpg.size(), &got);
            jpg.resize(got);
        }
        st->Release();
        if (jpg.size() > 1000) return jpg;
        throw std::runtime_error("the Esri photo could not be made");
    }
    throw std::runtime_error("Esri has no photo here");
}
Photo fetch_photo(double lat, double lon, double feet, int px, const Str& prefer) {
    bool esri_first = prefer != "usgs";
    Str err;
    for (int i = 0; i < 2; i++) {
        bool esri = (i == 0) == esri_first;
        try {
            return esri ? Photo{esri_photo(lat, lon, feet, px), ESRI_CREDIT} : Photo{usgs_photo(lat, lon, feet, px), USGS_CREDIT};
        } catch (std::exception& e) {
            if (err.empty()) err = e.what();
        }
    }
    throw std::runtime_error("No aerial photo: " + err);
}
// The station address from Settings > Station: the US Census geocoder for US addresses, then OpenStreetMap's
// Nominatim (worldwide, one search per click, as its usage policy asks).
std::optional<LatLon> census_geocode(const Str& address, Str& err) {
    auto r = http_get("https://geocoding.geo.census.gov/geocoder/locations/onelineaddress?address=" + u::url_encode(address) +
                          "&benchmark=Public_AR_Current&format=json", 30000);
    if (!r.ok()) { err = r.error.empty() ? "the address lookup answered " + std::to_string(r.status) : r.error; return std::nullopt; }
    bool ok = false;
    Json j = Json::parse(r.body, &ok);
    const Json& m = j["result"]["addressMatches"];
    if (!ok || m.size() == 0) { err = "the address was not found"; return std::nullopt; }
    LatLon ll;
    ll.lat = m.a[0]["coordinates"]["y"].num();
    ll.lon = m.a[0]["coordinates"]["x"].num();
    return ll;
}
std::optional<LatLon> osm_geocode(const Str& address, Str& err) {
    auto r = http_get("https://nominatim.openstreetmap.org/search?format=jsonv2&limit=1&q=" + u::url_encode(address), 30000);
    if (!r.ok()) { err = r.error.empty() ? "the address lookup answered " + std::to_string(r.status) : r.error; return std::nullopt; }
    bool ok = false;
    Json j = Json::parse(r.body, &ok);
    if (!ok || j.size() == 0) { err = "the address was not found"; return std::nullopt; }
    LatLon ll;
    ll.lat = std::atof(j.a[0]["lat"].str().c_str());
    ll.lon = std::atof(j.a[0]["lon"].str().c_str());
    if (ll.lat == 0 && ll.lon == 0) { err = "the address was not found"; return std::nullopt; }
    return ll;
}
bool us_country(const Str& c) {
    return c.empty() || c == "United States" || c == "Alaska" || c == "Hawaii" || c == "Puerto Rico" || c == "US Virgin Islands" || c == "Guam";
}
std::optional<LatLon> geocode(const Str& address, const Str& country, Str& err) {
    if (us_country(country))
        if (auto ll = census_geocode(address, err)) return ll;
    Str e2;
    if (!country.empty()) {   // with the callsign's country first, then alone (a station away from home)
        if (auto ll = osm_geocode(address + ", " + country, e2)) return ll;
        Sleep(1100);          // Nominatim: at most one search a second
    }
    if (auto ll = osm_geocode(address, e2)) return ll;
    if (err.empty()) err = e2;
    return std::nullopt;
}
Str station_address(const Settings& s) {
    StrVec p;
    for (auto k : {"my_street", "my_city"}) if (!u::trim(u::get(s, k)).empty()) p.push_back(u::trim(u::get(s, k)));
    Str sz = u::trim(u::get(s, "my_state") + " " + u::get(s, "my_zip"));
    if (!sz.empty()) p.push_back(sz);
    return u::join(p, ", ");
}

// ---------- picking the antenna's spot on the photo ----------
class PlaceWin : public Window {
public:
    PlaceWin(Window* owner, App* app, const Ant& a, const std::vector<Ant>& others) : app_(app) {
        prefer_ = u::get(app->settings, "rf_photo", "esri");
        create("Antenna location: " + (a.name.empty() ? Str("antenna") : a.name), 820, 760, owner, true, true, 560, 520);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        Str hint = "Click the photo where the antenna is (the feed point, or the base of a vertical or tower). "
                   "Closer and Farther change the view; the spot stays where you clicked.";
        root.add(label(hint, nullptr, 0), 0, 0, S(780), line_h() * 2 + S(4), EW);
        box_.create(this);
        box_.cursor = LoadCursor(nullptr, IDC_CROSS);
        box_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        box_.click = [this](int x, int y) { clicked(x, y); };
        root.add(box_.hwnd, 1, 0, S(640), S(560), NSEW);
        root.row_weight(1, 1);
        Grid* b = root.add_grid(2, 0, EW);
        b->hgap = S(8);
        b->col_weight(3, 1);
        b->add(button("Closer", [this]() { zoom(0.5); }), 0, 0, button_w("Closer"), button_h(), W_);
        b->add(button("Farther", [this]() { zoom(2); }), 0, 1, button_w("Farther"), button_h(), W_);
        b->add(button("Find my address again", [this]() { find_address(); }), 0, 2, button_w("Find my address again"), button_h(), W_);
        status_ = label("", f_small);
        b->add(status_, 0, 3, S(200), line_h(f_small), EW);
        b->add(button("Use this spot", [this]() {
                   if (have_spot_) close(1);
                   else set_text(status_, "Click the photo where the antenna is first.");
               }, true), 0, 4, button_w("Use this spot") + S(16), button_h(), E_);
        b->add(button("Cancel", [this]() { close(0); }), 0, 5, button_w("Cancel"), button_h(), E_);
        if (a.placed) { lat = cy_ = a.lat; lon = cx_ = a.lon; have_spot_ = true; load(); }
        else {
            const Ant* o = nullptr;
            for (auto& x : others) if (x.placed) { o = &x; break; }
            if (o) { cy_ = o->lat; cx_ = o->lon; load(); }
            else find_address();
        }
    }
    double lat = 0, lon = 0;
private:
    App* app_;
    PaintBox box_;
    HWND status_ = nullptr;
    std::unique_ptr<Bitmap> photo_;
    double cy_ = 0, cx_ = 0, feet_ = 300, shown_feet_ = 300, shown_y_ = 0, shown_x_ = 0;
    Str prefer_, credit_;
    bool have_spot_ = false, busy_ = false;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
public:
    ~PlaceWin() override { *alive_ = false; }
private:
    void find_address() {
        Str addr = station_address(app_->settings);
        if (u::trim(u::get(app_->settings, "my_street")).empty()) {
            auto g = grid_to_latlon(app_->my_grid());
            if (!g) { set_text(status_, "Enter your street address (or grid) in Settings > Station first."); return; }
            cy_ = g->lat; cx_ = g->lon; feet_ = 2000;
            set_text(status_, "No street address in Settings > Station: showing your grid square. Zoom in with Closer.");
            load();
            return;
        }
        Str country;
        if (app_->resolver)
            if (auto c = app_->resolver->resolve(u::upper(u::trim(u::get(app_->settings, "station_callsign"))))) country = c->country;
        set_text(status_, "Finding " + addr + "...");
        auto alive = alive_;
        run_bg<std::pair<bool, LatLon>>(
            [addr, country]() {
                Str err;
                auto ll = geocode(addr, country, err);
                if (!ll) throw std::runtime_error(err);
                return std::make_pair(true, *ll);
            },
            [this, alive](std::pair<bool, LatLon> r) {
                if (!*alive) return;
                cy_ = r.second.lat; cx_ = r.second.lon; feet_ = 300;
                load();
            },
            [this, alive](const Str& e) {
                if (!*alive) return;
                auto g = grid_to_latlon(app_->my_grid());
                set_text(status_, "Your address could not be found (" + e + ")" + (g ? ": showing your grid square." : "."));
                if (g) { cy_ = g->lat; cx_ = g->lon; feet_ = 2000; load(); }
            });
    }
    void zoom(double k) {
        if (have_spot_) { cy_ = lat; cx_ = lon; }
        feet_ = std::clamp(feet_ * k, 75.0, 20000.0);
        load();
    }
    void load() {
        if (busy_) return;
        busy_ = true;
        set_text(status_, "Getting the aerial photo...");
        double y = cy_, x = cx_, f = feet_;
        Str pref = prefer_;
        auto alive = alive_;
        run_bg<Photo>([y, x, f, pref]() { return fetch_photo(y, x, f, 900, pref); },
                    [this, alive, y, x, f](Photo ph) {
                        if (!*alive) return;
                        busy_ = false;
                        photo_ = decode_jpeg(ph.jpeg);
                        credit_ = ph.source;
                        shown_y_ = y; shown_x_ = x; shown_feet_ = f;
                        set_text(status_, u::fmt("%s ft across.", u::commas((long long)f).c_str()));
                        box_.redraw();
                    },
                    [this, alive](const Str& e) {
                        if (!*alive) return;
                        busy_ = false;
                        set_text(status_, e);
                    });
    }
    RectF area(int w, int h) {
        float s = (float)std::min(w, h);
        return RectF((w - s) / 2, (h - s) / 2, s, s);
    }
    void draw(Graphics& g, int w, int h) {
        g.Clear(Color(255, 0xe8, 0xe8, 0xe8));
        RectF a = area(w, h);
        if (photo_) g.DrawImage(photo_.get(), a);
        else {
            SolidBrush ink(Color(255, 0x60, 0x60, 0x60));
            Font f(L"Segoe UI", 11);
            g.DrawString(L"Loading the aerial photo...", -1, &f, PointF(a.X + 20, a.Y + 20), &ink);
            return;
        }
        // scale bar
        double px_ft = a.Width / shown_feet_;
        double bar = shown_feet_ <= 150 ? 25 : shown_feet_ <= 400 ? 50 : shown_feet_ <= 1500 ? 200 : shown_feet_ <= 6000 ? 1000 : 5000;
        float bx = a.X + 12, by = a.Y + a.Height - 22;
        SolidBrush white(Color(220, 255, 255, 255)), black(Color(255, 0, 0, 0));
        g.FillRectangle(&white, bx - 6, by - 18, (REAL)(bar * px_ft + 60), 30.0f);
        Pen p(Color(255, 0, 0, 0), 3);
        g.DrawLine(&p, bx, by, (REAL)(bx + bar * px_ft), by);
        Font f(L"Segoe UI", 9);
        g.DrawString(u::W(u::commas((long long)bar) + " ft").c_str(), -1, &f, PointF((REAL)(bx + bar * px_ft + 4), by - 9), &black);
        {   // the photo's credit, as its maker asks
            Font cf(L"Segoe UI", 7.5f);
            std::wstring cr = u::W("Photo: " + credit_);
            RectF box;
            g.MeasureString(cr.c_str(), -1, &cf, PointF(0, 0), &box);
            float cx = a.X + a.Width - box.Width - 4, cy = a.Y + a.Height - box.Height - 2;
            SolidBrush back(Color(190, 255, 255, 255));
            g.FillRectangle(&back, cx - 2, cy, box.Width + 4, box.Height);
            g.DrawString(cr.c_str(), -1, &cf, PointF(cx, cy), &black);
        }
        if (!have_spot_) return;
        double x0, y0, x1, y1;
        to_merc(shown_y_, shown_x_, x0, y0);
        to_merc(lat, lon, x1, y1);
        double m_px = a.Width / (shown_feet_ * 0.3048 / std::cos(shown_y_ * PI / 180));
        float sx = (float)(a.X + a.Width / 2 + (x1 - x0) * m_px), sy = (float)(a.Y + a.Height / 2 - (y1 - y0) * m_px);
        Pen ring(Color(255, 0, 0, 0), 2), cross(Color(255, 255, 230, 0), 2);
        SolidBrush dot(Color(255, 255, 230, 0));
        g.DrawLine(&cross, sx - 18, sy, sx - 6, sy);
        g.DrawLine(&cross, sx + 6, sy, sx + 18, sy);
        g.DrawLine(&cross, sx, sy - 18, sx, sy - 6);
        g.DrawLine(&cross, sx, sy + 6, sx, sy + 18);
        g.FillEllipse(&dot, sx - 5, sy - 5, 10.0f, 10.0f);
        g.DrawEllipse(&ring, sx - 5, sy - 5, 10.0f, 10.0f);
    }
    void clicked(int x, int y) {
        if (!photo_) return;
        RECT rc;
        GetClientRect(box_.hwnd, &rc);
        RectF a = area(rc.right, rc.bottom);
        if (x < a.X || y < a.Y || x > a.X + a.Width || y > a.Y + a.Height) return;
        double x0, y0;
        to_merc(shown_y_, shown_x_, x0, y0);
        double m_px = (shown_feet_ * 0.3048 / std::cos(shown_y_ * PI / 180)) / a.Width;
        from_merc(x0 + (x - a.X - a.Width / 2) * m_px, y0 - (y - a.Y - a.Height / 2) * m_px, lat, lon);
        have_spot_ = true;
        set_text(status_, u::fmt("Antenna at %.6f, %.6f", lat, lon));
        box_.redraw();
    }
};

// ---------- PDF ----------
// A small PDF writer: Letter pages, the standard Helvetica / Symbol fonts and JPEG pictures.
const short HELV[95] = {278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
                        556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
                        667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556,
                        556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584};
const short HELVB[95] = {278, 333, 474, 556, 556, 889, 722, 238, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
                         556, 556, 333, 333, 584, 584, 584, 611, 975, 722, 722, 722, 722, 667, 611, 778, 722, 278, 556, 722, 611, 833, 722, 778,
                         667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 333, 278, 333, 584, 556, 333, 556, 611, 556, 611, 556, 333, 611,
                         611, 278, 278, 556, 278, 889, 611, 611, 611, 611, 389, 556, 333, 611, 556, 778, 556, 556, 500, 389, 280, 389, 584};
// UTF-8 to the PDF's WinAnsi characters
Str winansi(const Str& s) {
    Str o;
    std::wstring w = u::W(s);
    for (wchar_t c : w) {
        if (c < 0x80) o += (char)c;
        else if (c >= 0xA0 && c <= 0xFF) o += (char)c;
        else if (c == 0x2013) o += (char)0x96;
        else if (c == 0x2014) o += (char)0x97;
        else if (c == 0x2022) o += (char)0x95;
        else if (c == 0x2019) o += '\'';
        else if (c == 0x2264) o += "<=";
        else if (c == 0x2265) o += ">=";
        else o += '?';
    }
    return o;
}
enum PF { HV = 1, HB = 2, SYM = 3, HI = 4 };
double text_width(const Str& ansi, int font, double size) {
    double w = 0;
    for (unsigned char c : ansi) {
        if (font == SYM) w += 550;
        else if (c >= 32 && c < 127) w += (font == HB ? HELVB : HELV)[c - 32];
        else w += 556;
    }
    return w * size / 1000;
}
struct PdfImage { Str jpeg; int w = 0, h = 0, comps = 3; };
bool jpeg_size(const Str& j, int& w, int& h, int& comps) {
    size_t i = 2;
    while (i + 9 < j.size()) {
        if ((unsigned char)j[i] != 0xFF) { i++; continue; }
        unsigned char m = (unsigned char)j[i + 1];
        int len = ((unsigned char)j[i + 2] << 8) | (unsigned char)j[i + 3];
        if ((m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) || (m >= 0xC9 && m <= 0xCB) || (m >= 0xCD && m <= 0xCF)) {
            h = ((unsigned char)j[i + 5] << 8) | (unsigned char)j[i + 6];
            w = ((unsigned char)j[i + 7] << 8) | (unsigned char)j[i + 8];
            comps = (unsigned char)j[i + 9];
            return w > 0 && h > 0;
        }
        i += 2 + len;
    }
    return false;
}
class Pdf {
public:
    static constexpr double W = 612, H = 792, M = 54;   // Letter, 3/4 in. margins
    double y = M;                                       // from the top of the page
    void new_page() {
        flush();
        open_ = true;
        y = M;
    }
    void flush_page() { flush(); y = M; }   // the next text starts a new page
    void need(double h) { if (!open_ || y + h > H - M - 14) new_page(); }
    // plain text; "{S}" switches to the Symbol font and "{/}" back (for the square root and pi)
    double text(double x, double yy, const Str& s, double size, int font = HV) {
        double cx = x;
        int f = font;
        size_t i = 0;
        while (i < s.size()) {
            size_t a = s.find('{', i);
            Str part = s.substr(i, a == Str::npos ? Str::npos : a - i);
            if (!part.empty()) {
                Str an = f == SYM ? part : winansi(part);
                put(u::fmt("BT /F%d %.2f Tf %.2f %.2f Td (%s) Tj ET\n", f, size, cx, H - yy, esc(an).c_str()));
                cx += text_width(an, f, size);
            }
            if (a == Str::npos) break;
            size_t b = s.find('}', a);
            Str tag = s.substr(a + 1, b - a - 1);
            f = tag == "S" ? SYM : tag == "B" ? HB : tag == "I" ? HI : font;
            i = b + 1;
        }
        return cx - x;
    }
    double width(const Str& s, double size, int font = HV) { return text_width(winansi(s), font, size); }
    // a paragraph, wrapped at the margins; returns its height
    void para(const Str& s, double size = 10, int font = HV, double indent = 0) {
        double maxw = W - 2 * M - indent, lh = size * 1.3;
        StrVec words = u::split(s, ' ', true);
        Str line;
        auto out = [&]() { need(lh); text(M + indent, y + size, line, size, font); y += lh; line.clear(); };
        for (auto& w : words) {
            Str t = line.empty() ? w : line + " " + w;
            if (width(t, size, font) > maxw && !line.empty()) { out(); line = w; }
            else line = t;
        }
        if (!line.empty()) out();
        y += size * 0.35;
    }
    void heading(const Str& s, double size = 13) {
        need(size * 3 + 60);   // never alone at the bottom of a page
        y += size * 0.6;
        text(M, y + size, s, size, HB);
        y += size * 1.5;
    }
    void color(double r, double g, double b, bool fill) { put(u::fmt("%.3f %.3f %.3f %s\n", r, g, b, fill ? "rg" : "RG")); }
    void line(double x0, double y0, double x1, double y1, double wdt = 0.5, bool dashed = false) {
        put(u::fmt("%.2f w %s%.2f %.2f m %.2f %.2f l S [] 0 d\n", wdt, dashed ? "[4 3] 0 d " : "", x0, H - y0, x1, H - y1));
    }
    void rect(double x, double yy, double w, double h, bool fill, double wdt = 0.5) {
        put(u::fmt("%.2f w %.2f %.2f %.2f %.2f re %s\n", wdt, x, H - yy - h, w, h, fill ? "f" : "S"));
    }
    void circle(double cx, double cy, double r, bool fill, double wdt = 1, bool dashed = false) {
        const double k = 0.5523 * r;
        double Y = H - cy;
        Str d = dashed ? "[5 3] 0 d " : "";
        put(u::fmt("%.2f w %s%.2f %.2f m %.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c "
                   "%.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c %s [] 0 d\n",
                   wdt, d.c_str(), cx + r, Y, cx + r, Y + k, cx + k, Y + r, cx, Y + r, cx - k, Y + r, cx - r, Y + k, cx - r, Y,
                   cx - r, Y - k, cx - k, Y - r, cx, Y - r, cx + k, Y - r, cx + r, Y - k, cx + r, Y, fill ? "f" : "S"));
    }
    void clip(double x, double yy, double w, double h) { put(u::fmt("q %.2f %.2f %.2f %.2f re W n\n", x, H - yy - h, w, h)); }
    void unclip() { put("Q\n"); }
    int add_image(const Str& jpeg) {
        PdfImage im;
        im.jpeg = jpeg;
        if (!jpeg_size(jpeg, im.w, im.h, im.comps)) return -1;
        images_.push_back(im);
        return (int)images_.size() - 1;
    }
    void image(int i, double x, double yy, double w, double h) {
        put(u::fmt("q %.2f 0 0 %.2f %.2f %.2f cm /Im%d Do Q\n", w, h, x, H - yy - h, i));
    }
    void footer(const Str& left) { footer_ = left; }
    Str build() {
        flush();
        std::vector<Str> objs;   // objects 1..n
        int n_fonts = 4;
        int first_img = 3 + n_fonts;
        int first_page = first_img + (int)images_.size();
        int np = (int)pages_.size();
        Str kids;
        for (int i = 0; i < np; i++) kids += std::to_string(first_page + i * 2) + " 0 R ";
        objs.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        objs.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(np) + " >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Symbol >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Oblique /Encoding /WinAnsiEncoding >>");
        Str xo;
        for (size_t i = 0; i < images_.size(); i++) {
            auto& im = images_[i];
            objs.push_back(u::fmt("<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /%s /BitsPerComponent 8 "
                                  "/Filter /DCTDecode /Length %llu >>\nstream\n", im.w, im.h, im.comps == 1 ? "DeviceGray" : "DeviceRGB",
                                  (unsigned long long)im.jpeg.size()) + im.jpeg + "\nendstream");
            xo += u::fmt("/Im%d %d 0 R ", (int)i, first_img + (int)i);
        }
        Str res = "<< /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R /F4 6 0 R >> /XObject << " + xo + ">> >>";
        for (int i = 0; i < np; i++) {
            Str c = pages_[i];
            objs.push_back(u::fmt("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources %s /Contents %d 0 R >>", res.c_str(),
                                  first_page + i * 2 + 1));
            objs.push_back(u::fmt("<< /Length %llu >>\nstream\n", (unsigned long long)c.size()) + c + "\nendstream");
        }
        Str out = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
        std::vector<size_t> off;
        for (size_t i = 0; i < objs.size(); i++) {
            off.push_back(out.size());
            out += std::to_string(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
        }
        size_t xref = out.size();
        out += u::fmt("xref\n0 %d\n0000000000 65535 f \n", (int)objs.size() + 1);
        for (size_t o : off) out += u::fmt("%010llu 00000 n \n", (unsigned long long)o);
        out += u::fmt("trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%llu\n%%%%EOF\n", (int)objs.size() + 1, (unsigned long long)xref);
        return out;
    }
private:
    std::vector<Str> pages_;
    Str cur_, footer_;
    bool open_ = false;
    std::vector<PdfImage> images_;
    void put(const Str& s) {
        if (!open_) { open_ = true; y = y < M ? M : y; }
        cur_ += s;
    }
    void flush() {
        if (!open_) return;
        int n = (int)pages_.size() + 1;
        Str c = cur_;
        cur_.clear();
        // page footer
        Str f = u::fmt("BT /F1 8 Tf %.2f %.2f Td (%s) Tj ET\n", M, 30.0, esc(winansi(footer_)).c_str());
        Str pn = "Page " + std::to_string(n);
        f += u::fmt("BT /F1 8 Tf %.2f %.2f Td (%s) Tj ET\n", W - M - text_width(pn, HV, 8), 30.0, pn.c_str());
        pages_.push_back(c + "0 0 0 rg 0 0 0 RG\n" + f);
        open_ = false;
    }
    static Str esc(const Str& s) {
        Str o;
        for (char c : s) {
            if (c == '(' || c == ')' || c == '\\') o += '\\';
            o += c;
        }
        return o;
    }
};

// ---------- the window ----------
class RfWindow : public Window {
public:
    static RfWindow* g_win;
    explicit RfWindow(App* app) : app_(app) {
        ants_ = from_json(u::get(app->settings, "rf_station"));
        if (ants_.empty()) ants_.push_back(new_ant());
        create("RF Exposure - station evaluation (FCC 47 CFR 1.1307, 1.1310)", 1240, 760, app, true, false, 980, 600);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        const int eh = edit_h(), lh = line_h(f_small);

        // antennas (left) and the selected one's details (right)
        Grid* top = root.add_grid(0, 0, EW);
        top->hgap = S(12);
        top->col_weight(1, 1);
        Grid* left = top->add_grid(0, 0, NSEW);
        left->vgap = S(4);
        left->add(label("Antennas at this station  (Antenna menu: add, copy, remove)", f_small_bold), 0, 0, S(300), lh, W_);
        ants_lv_.attach(this, listview(LVS_SINGLESEL | LVS_SHOWSELALWAYS));
        ants_lv_.columns({"Antenna", "Model", "Spot"}, {130, 170, 60});
        ants_lv_.sortable = false;
        ants_lv_.on_click = [this](int r) { if (r >= 0 && r < (int)ants_.size() && r != cur_) { cur_ = r; show_ant(); } };
        left->add(ants_lv_.hwnd, 1, 0, S(380), S(250), NSEW);
        left->row_weight(1, 1);

        Grid* d = top->add_grid(0, 1, NSEW);
        d->hgap = S(8);
        d->vgap = S(3);
        int r = 0;
        auto lbl = [&](const Str& t, int row, int col, int cs = 1) { d->add(label(t, f_small), row, col, text_w(t, f_small), lh, W_, cs); };
        lbl("Name (for the report)", r, 0);
        lbl("Antenna model (fills in the gains and size)", r, 1, 3);
        r++;
        name_ = edit();
        d->add(name_, r, 0, edit_w(20), eh, W_);
        StrVec models;
        for (auto& c : CATALOG) models.push_back(c.name);
        model_ = combo(models, false, "", [this]() { model_changed(); });
        d->add(model_, r, 1, edit_w(44), eh, W_, 3);
        r++;
        lbl("Type", r, 0);
        lbl("Height above ground (ft)", r, 1);
        lbl("Longest size (ft)", r, 2);
        r++;
        type_ = edit();
        d->add(type_, r, 0, edit_w(20), eh, W_);
        height_ = edit();
        d->add(height_, r, 1, edit_w(8), eh, W_);
        length_ = edit();
        d->add(length_, r, 2, edit_w(8), eh, W_);
        r++;
        lbl("Feed line", r, 0);
        lbl("Feed line length (ft)", r, 1);
        r++;
        StrVec cables;
        for (auto& c : CABLES) cables.push_back(c.name);
        coax_ = combo(cables, false, "", [this]() { if (!loading_) { ant().coax = combo_text(coax_); changed(); } });
        d->add(coax_, r, 0, edit_w(24), eh, W_);
        coax_ft_ = edit();
        d->add(coax_ft_, r, 1, edit_w(8), eh, W_);
        ground_ = check("Include ground reflection (recommended)", true, [this]() { if (!loading_) { ant().ground = checked(ground_); changed(); } });
        d->add(ground_, r, 2, text_w("Include ground reflection (recommended)") + S(26), eh, W_, 2);
        r++;
        lbl("Closest the public can get (ft)", r, 0);
        lbl("Closest you or your household can get (ft)", r, 1, 2);
        r++;
        public_ = edit();
        d->add(public_, r, 0, edit_w(8), eh, W_);
        house_ = edit();
        d->add(house_, r, 1, edit_w(8), eh, W_);
        r++;
        spot_ = label("", f_small);
        d->add(spot_, r, 0, S(340), lh, W_, 2);
        d->add(button("Place on aerial photo...", [this]() { place(); }), r, 2, button_w("Place on aerial photo..."), button_h(), W_, 2);

        // the bands
        Str hint = "Bands used with this antenna. Click a band to change it below; only ticked bands (Use = yes) go in the report. "
                   "Distances are from the antenna; limits in mW/cm\xC2\xB2.";
        root.add(label(hint, f_small), 1, 0, S(900), lh, EW);
        bands_lv_.attach(this, listview(LVS_SINGLESEL | LVS_SHOWSELALWAYS));
        bands_lv_.columns({"Use", "Band", "MHz", "Watts", "Mode", "On / off min", "Gain dBi", "Feed loss dB", "Avg W 6 / 30 min",
                           "Ctrl limit", "Ctrl ft", "Public limit", "Public ft", "Result"},
                          {40, 48, 62, 52, 90, 80, 62, 76, 104, 66, 58, 74, 64, 150});
        bands_lv_.sortable = false;
        bands_lv_.on_click = [this](int row) { band_ = row; show_band(); };
        bands_lv_.on_dblclick = [this]() {
            if (band_ >= 0 && band_ < (int)ant().bands.size()) { ant().bands[band_].on = !ant().bands[band_].on; show_band(); changed(); }
        };
        bands_lv_.row_bg = [this](int row) -> COLORREF {
            if (row < 0 || row >= (int)ant().bands.size() || !ant().bands[row].on) return CLR_DEFAULT;
            Str v = verdict(calc(ant(), ant().bands[row]));
            if (v.rfind("TOO", 0) == 0) return RGB(0xf8, 0xd0, 0xcc);
            if (v.rfind("Complies", 0) == 0) return RGB(0xd8, 0xf0, 0xd8);
            return CLR_DEFAULT;
        };
        root.add(bands_lv_.hwnd, 2, 0, S(900), S(200), NSEW);
        root.row_weight(2, 1);

        Grid* be = root.add_grid(3, 0, W_);
        be->hgap = S(8);
        int c = 0;
        auto put = [&](const Str& t, HWND h, int w) {
            be->add(label(t, f_small), 0, c, text_w(t, f_small), lh, W_);
            be->add(h, 1, c++, w, eh, W_);
            return h;
        };
        use_ = check("Use this band", true, [this]() { if (!loading_ && band_ok()) { cur_band().on = checked(use_); changed(); } });
        be->add(use_, 1, c++, text_w("Use this band") + S(26), eh, W_);
        band_lbl_ = label("", f_bold);
        put("Band", band_lbl_, S(60));
        mhz_ = put("Frequency (MHz)", edit(), edit_w(9));
        watts_ = put("Transmitter power (W)", edit(), edit_w(8));
        StrVec modes;
        for (auto& m : RF_MODES) modes.push_back(m.name);
        mode_ = put("Mode (duty cycle)", combo(modes, false, "", [this]() {
                        if (!loading_ && band_ok()) {
                            int i = (int)SendMessageW(mode_, CB_GETCURSEL, 0, 0);
                            if (i >= 0) { cur_band().mode = i; changed(); }
                        }
                    }), edit_w(46));
        StrVec mins, mins0;
        for (int i = 1; i <= 30; i++) mins.push_back(std::to_string(i));
        for (int i = 0; i <= 30; i++) mins0.push_back(std::to_string(i));
        tx_ = put("Transmit (min)", combo(mins, false, "", [this]() { if (!loading_ && band_ok()) { cur_band().tx = (int)u::to_int(combo_text(tx_)).value_or(5); changed(); } }), edit_w(5));
        rx_ = put("then receive (min)", combo(mins0, false, "", [this]() { if (!loading_ && band_ok()) { cur_band().rx = (int)u::to_int(combo_text(rx_)).value_or(10); changed(); } }), edit_w(5));
        gain_ = put("Gain (dBi)", edit(), edit_w(7));

        status_ = label("", f_small);
        root.add(status_, 4, 0, S(900), lh * 2 + S(2), EW);

        // typing in a box changes the antenna or band at once
        auto num_edit = [this](HWND h, std::function<void(double)> set) {
            on_command(h, [this, h, set](int code) {
                if (code != EN_CHANGE || loading_) return;
                auto v = u::to_double(u::trim(text(h)));
                set(v.value_or(0));
                changed();
            });
        };
        on_command(name_, [this](int code) { if (code == EN_CHANGE && !loading_) { ant().name = text(name_); changed(false); fill_ants(); } });
        on_command(type_, [this](int code) { if (code == EN_CHANGE && !loading_) { ant().type = text(type_); changed(false); } });
        num_edit(height_, [this](double v) { ant().height = v; });
        num_edit(length_, [this](double v) { ant().length = v; });
        num_edit(coax_ft_, [this](double v) { ant().coax_ft = v; });
        num_edit(public_, [this](double v) { ant().public_ft = v; });
        num_edit(house_, [this](double v) { ant().house_ft = v; });
        num_edit(mhz_, [this](double v) { if (band_ok()) cur_band().mhz = v; });
        num_edit(watts_, [this](double v) { if (band_ok()) cur_band().watts = v; });
        num_edit(gain_, [this](double v) { if (band_ok()) cur_band().gain = v; });

        HMENU bar = CreateMenu(), fm = CreatePopupMenu(), am = CreatePopupMenu(), pm = CreatePopupMenu(), hm = CreatePopupMenu();
        AppendMenuW(pm, MF_STRING, 231, L"Esri World Imagery (sharper, worldwide)");
        AppendMenuW(pm, MF_STRING, 232, L"USGS aerial photo (USA only, public domain)");
        photo_menu_ = pm;
        AppendMenuW(fm, MF_STRING, 201, L"Make FCC report (PDF)...\tCtrl+P");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 202, L"Close");
        AppendMenuW(am, MF_STRING, 211, L"Add antenna");
        AppendMenuW(am, MF_STRING, 212, L"Copy this antenna");
        AppendMenuW(am, MF_STRING, 213, L"Remove this antenna...");
        AppendMenuW(am, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(am, MF_STRING, 214, L"Place on aerial photo...");
        AppendMenuW(am, MF_STRING, 215, L"Use every band of this antenna");
        AppendMenuW(am, MF_STRING, 216, L"Set every band's power and mode like the highlighted band");
        AppendMenuW(hm, MF_STRING, 221, L"RF Exposure in the guide");
        AppendMenuW(hm, MF_STRING, 222, L"ARRL RF exposure page (web)");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)am, L"Antenna");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)pm, L"Photo source");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)hm, L"Help");
        SetMenu(hwnd, bar);
        on_menu(201, [this]() { report(); });
        on_menu(202, [this]() { close(); });
        on_menu(211, [this]() { ants_.push_back(new_ant()); cur_ = (int)ants_.size() - 1; changed(false); fill_ants(); show_ant(); });
        on_menu(212, [this]() {
            Ant a = ant();
            a.name += " (copy)";
            ants_.push_back(a);
            cur_ = (int)ants_.size() - 1;
            changed(false);
            fill_ants();
            show_ant();
        });
        on_menu(213, [this]() {
            if (!ask(this, "Remove " + label_of(ant()) + " from the station?")) return;
            ants_.erase(ants_.begin() + cur_);
            if (ants_.empty()) ants_.push_back(new_ant());
            cur_ = std::min(cur_, (int)ants_.size() - 1);
            changed(false);
            fill_ants();
            show_ant();
        });
        on_menu(214, [this]() { place(); });
        on_menu(215, [this]() { for (auto& b : ant().bands) b.on = true; changed(); show_band(); });
        on_menu(216, [this]() {
            if (!band_ok()) { warn(this, "Click a band first."); return; }
            BandUse m = cur_band();
            for (auto& b : ant().bands) { b.watts = m.watts; b.mode = m.mode; b.tx = m.tx; b.rx = m.rx; }
            changed();
        });
        on_menu(221, []() { open_guide(); });
        on_menu(231, [this]() { set_photo("esri"); });
        on_menu(232, [this]() { set_photo("usgs"); });
        set_photo(u::get(app_->settings, "rf_photo", "esri"));
        on_menu(222, []() { ShellExecuteW(nullptr, L"open", L"https://www.arrl.org/rf-exposure", nullptr, nullptr, SW_SHOWNORMAL); });
        on_destroy = [this]() { save_now(); *alive_ = false; g_win = nullptr; };
        destroy_later();
        fill_ants();
        show_ant();
        show();
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == 'P' && GetKeyState(VK_CONTROL) < 0) { report(); return true; }
        return false;
    }
private:
    App* app_;
    std::vector<Ant> ants_;
    int cur_ = 0, band_ = -1, save_timer_ = 0;
    bool loading_ = false;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    ListView ants_lv_, bands_lv_;
    HMENU photo_menu_ = nullptr;
    void set_photo(const Str& s) {   // the other is still used when this one has no photo
        CheckMenuRadioItem(photo_menu_, 231, 232, s == "usgs" ? 232 : 231, MF_BYCOMMAND);
        if (s == u::get(app_->settings, "rf_photo", "esri")) return;
        app_->settings["rf_photo"] = s;
        app_->log->set_settings({{"rf_photo", s}});
    }
    HWND name_ = nullptr, model_ = nullptr, type_ = nullptr, height_ = nullptr, length_ = nullptr, coax_ = nullptr, coax_ft_ = nullptr;
    HWND ground_ = nullptr, public_ = nullptr, house_ = nullptr, spot_ = nullptr, status_ = nullptr;
    HWND use_ = nullptr, band_lbl_ = nullptr, mhz_ = nullptr, watts_ = nullptr, mode_ = nullptr, tx_ = nullptr, rx_ = nullptr, gain_ = nullptr;

    Ant& ant() { return ants_[cur_]; }
    bool band_ok() { return band_ >= 0 && band_ < (int)ant().bands.size(); }
    BandUse& cur_band() { return ant().bands[band_]; }
    static Str label_of(const Ant& a) { return a.name.empty() ? (a.model.empty() ? Str("this antenna") : a.model) : a.name; }
    double default_watts() {
        double w = u::to_double(u::get(app_->settings, "power", "")).value_or(0);
        return w > 0 ? w : 100;
    }
    Ant new_ant() {
        Ant a;
        a.name = "Antenna " + std::to_string(ants_.size() + 1);
        apply_model(a, CATALOG[0], default_watts());
        for (auto& b : a.bands) b.on = b.band == "40m" || b.band == "20m";
        for (auto& o : ants_) if (o.placed) { a.lat = o.lat; a.lon = o.lon; break; }   // same yard; placed only when clicked
        if (!ants_.empty()) { a.public_ft = ants_[0].public_ft; a.house_ft = ants_[0].house_ft; }
        return a;
    }
    void fill_ants() {
        std::vector<StrVec> rows;
        for (auto& a : ants_) rows.push_back({a.name, a.model, a.placed ? "placed" : "not yet"});
        ants_lv_.set_rows(rows);
        ants_lv_.select({cur_});
    }
    void show_ant() {
        loading_ = true;
        Ant& a = ant();
        set_text(name_, a.name);
        set_combo(model_, a.model);
        set_text(type_, a.type);
        set_text(height_, fnum(a.height));
        set_text(length_, a.length > 0 ? fnum(a.length) : "");
        set_combo(coax_, a.coax);
        set_text(coax_ft_, fnum(a.coax_ft));
        set_check(ground_, a.ground);
        set_text(public_, a.public_ft > 0 ? fnum(a.public_ft) : "");
        set_text(house_, a.house_ft > 0 ? fnum(a.house_ft) : "");
        show_spot();
        loading_ = false;
        band_ = a.bands.empty() ? -1 : 0;
        for (size_t i = 0; i < a.bands.size(); i++) if (a.bands[i].on) { band_ = (int)i; break; }
        fill_bands();
        show_band();
    }
    void show_spot() {
        Ant& a = ant();
        set_text(spot_, a.placed ? u::fmt("Antenna spot: %.6f, %.6f", a.lat, a.lon) : Str("Antenna spot: not placed yet (needed for the map)"));
    }
    void show_band() {
        loading_ = true;
        bool ok = band_ok();
        for (HWND h : {use_, mhz_, watts_, mode_, tx_, rx_, gain_}) ui::enable(h, ok);
        if (ok) {
            BandUse& b = cur_band();
            set_check(use_, b.on);
            set_text(band_lbl_, b.band);
            set_text(mhz_, u::fmt("%g", b.mhz));
            set_text(watts_, u::fmt("%g", b.watts));
            SendMessageW(mode_, CB_SETCURSEL, b.mode, 0);
            set_combo(tx_, std::to_string(b.tx));
            set_combo(rx_, std::to_string(b.rx));
            set_text(gain_, u::fmt("%g", b.gain));
            bands_lv_.select({band_});
        } else set_text(band_lbl_, "");
        loading_ = false;
        fill_bands();
    }
    void fill_bands() {
        std::vector<StrVec> rows;
        Ant& a = ant();
        int n_on = 0, n_bad = 0;
        double worst_c = 0, worst_u = 0;
        for (auto& b : a.bands) {
            Result r = calc(a, b);
            if (b.on) {
                n_on++;
                if (verdict(r).rfind("TOO", 0) == 0) n_bad++;
                worst_c = std::max(worst_c, r.rc_cm / 30.48);
                worst_u = std::max(worst_u, r.ru_cm / 30.48);
            }
            rows.push_back({b.on ? "yes" : "", b.band, u::fmt("%g", b.mhz), u::fmt("%g", b.watts), RF_MODES[b.mode].short_name,
                            std::to_string(b.tx) + " / " + std::to_string(b.rx), u::fmt("%.2f", b.gain), u::fmt("%.2f", r.loss_db),
                            fnum(r.pc) + " / " + fnum(r.pu), ftxt(r.lim.c, 3), ftxt(r.rc_cm / 30.48, 1), ftxt(r.lim.u, 3),
                            ftxt(r.ru_cm / 30.48, 1), b.on ? verdict(r) : ""});
        }
        bands_lv_.set_rows(rows);
        if (band_ok()) bands_lv_.select({band_}, false);
        Str s = u::fmt("%s: %d band%s in use. Largest distances: %.1f ft for you and your household (controlled), %.1f ft for the public "
                       "(uncontrolled).", label_of(a).c_str(), n_on, n_on == 1 ? "" : "s", worst_c, worst_u);
        if (n_bad) s += u::fmt("  %d band%s too close: lower the power, change the mode or time, or move the antenna.", n_bad, n_bad == 1 ? " is" : "s are");
        else if (a.public_ft <= 0) s += "  Enter how close the public can get to see if it complies.";
        s += "\nSame method as the ARRL RF Exposure Calculator (FCC OET Bulletin 65). Not for antennas less than 20 cm (8 in.) from a person.";
        set_text(status_, s);
    }
    void model_changed() {
        if (loading_) return;
        const CatAnt* c = find_cat(combo_text(model_));
        if (!c) return;
        apply_model(ant(), *c, default_watts());
        changed(false);
        fill_ants();
        show_ant();
    }
    void changed(bool refill = true) {
        if (refill) fill_bands();
        if (save_timer_) kill_timer(save_timer_);
        save_timer_ = after(700, [this]() { save_timer_ = 0; save_now(); });
    }
    void save_now() {
        Str j = to_json(ants_).dump();
        if (j == u::get(app_->settings, "rf_station")) return;
        app_->settings["rf_station"] = j;
        app_->log->set_settings({{"rf_station", j}});
    }
    void place() {
        std::vector<Ant> others;
        for (int i = 0; i < (int)ants_.size(); i++) if (i != cur_) others.push_back(ants_[i]);
        PlaceWin w(this, app_, ant(), others);
        if (w.run_modal() == 1) {
            ant().lat = w.lat;
            ant().lon = w.lon;
            ant().placed = true;
            changed(false);
            fill_ants();
            show_spot();
        }
    }

    // ---------- the report ----------
    void report() {
        save_now();
        std::vector<int> used;
        for (int i = 0; i < (int)ants_.size(); i++) {
            bool any = false;
            for (auto& b : ants_[i].bands) any = any || b.on;
            if (any) used.push_back(i);
        }
        if (used.empty()) { warn(this, "No antenna has a band ticked to use."); return; }
        StrVec missing;
        for (int i : used) {
            if (!ants_[i].placed) missing.push_back(label_of(ants_[i]) + ": not placed on the aerial photo (no map)");
            if (ants_[i].public_ft <= 0) missing.push_back(label_of(ants_[i]) + ": closest the public can get is not entered");
        }
        if (!missing.empty() && !ask(this, "Some details are missing:\n\n" + u::join(missing, "\n") + "\n\nMake the report anyway?")) return;
        Str call = u::upper(u::trim(u::get(app_->settings, "station_callsign")));
        Str fname = "RF Exposure " + (call.empty() ? Str("station") : call) + " " + u::utc_str("%Y-%m-%d") + ".pdf";
        wchar_t docs[MAX_PATH] = L"";
        SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, 0, docs);
        Str path = save_file(this, "Save the RF exposure report", "PDF document|*.pdf", "pdf", fname, u::N(docs));
        if (path.empty()) return;
        // the photos are fetched in the background, then the PDF is written here
        struct Job { double lat, lon, feet; };
        std::vector<Job> jobs;
        for (int i : used) {
            const Ant& a = ants_[i];
            jobs.push_back({a.lat, a.lon, a.placed ? std::max(200.0, 1.1 * ant_length(a)) : 0});
        }
        auto* pd = new ProgressDialog(this, "RF exposure report", false);
        pd->set_status("Getting the aerial photos...");
        auto alive = alive_;
        Str pref = u::get(app_->settings, "rf_photo", "esri");
        run_bg<std::vector<Photo>>(
            [jobs, pref]() {
                std::vector<Photo> out;
                for (auto& j : jobs) {
                    Photo p;
                    if (j.feet > 0) try { p = fetch_photo(j.lat, j.lon, j.feet, 1000, pref); } catch (...) {}
                    out.push_back(p);
                }
                return out;
            },
            [this, alive, pd, used, path](std::vector<Photo> photos) {
                pd->finish();
                if (!*alive) return;
                write_pdf(path, used, photos);
            },
            [this, alive, pd](const Str& e) {
                pd->finish();
                if (*alive) error(this, e);
            });
    }
    void write_pdf(const Str& path, const std::vector<int>& used, const std::vector<Photo>& photos) {
        const Settings& s = app_->settings;
        Str call = u::upper(u::trim(u::get(s, "station_callsign")));
        Pdf p;
        p.footer("RF exposure evaluation, " + (call.empty() ? Str("amateur station") : call) + ", " + u::utc_str("%Y-%m-%d") +
                 ". Prepared with OpenLogBook " APP_VERSION ".");
        p.new_page();
        // title and station
        p.text(Pdf::M, p.y + 20, "RF Exposure Evaluation", 20, HB);
        p.y += 30;
        p.text(Pdf::M, p.y + 12, "Amateur Radio Station " + (call.empty() ? Str("(callsign not set)") : call), 12, HB);
        p.y += 20;
        p.para("Routine environmental evaluation for RF exposure under 47 CFR 1.1307(b), 1.1310 and 97.13(c)(1), using the method of "
               "FCC OET Bulletin 65 (Edition 97-01) and its Supplement B for the Amateur Radio Service, the same method as the ARRL RF "
               "Exposure Calculator. Keep this evaluation with your station records; it is not filed with the FCC.", 9.5);
        p.heading("Station", 12);
        auto kv = [&](const Str& k, const Str& v) {
            p.need(14);
            p.text(Pdf::M, p.y + 10, k, 10, HB);
            p.text(Pdf::M + 150, p.y + 10, v.empty() ? Str("-") : v, 10);
            p.y += 14;
        };
        kv("Licensee", u::get(s, "my_name"));
        kv("Callsign", call);
        kv("Station address", station_address(s));
        kv("Grid square", u::get(s, "my_gridsquare"));
        kv("Date of evaluation", u::utc_str("%Y-%m-%d"));
        kv("Antennas evaluated", std::to_string(used.size()));
        p.y += 4;

        // limits and formulas, as letters
        p.heading("FCC exposure limits (47 CFR 1.1310, Table 1)", 12);
        {
            const double x[] = {Pdf::M, Pdf::M + 150, Pdf::M + 300};
            p.need(16 * 7);
            p.text(x[0], p.y + 10, "Frequency f (MHz)", 9, HB);
            p.text(x[1], p.y + 10, "Controlled, mW/cm\xC2\xB2 (6 min)", 9, HB);
            p.text(x[2], p.y + 10, "Uncontrolled, mW/cm\xC2\xB2 (30 min)", 9, HB);
            p.y += 14;
            const char* rows[][3] = {{"0.3 - 1.34", "100", "100"}, {"1.34 - 3.0", "100", "180 / f\xC2\xB2"},
                                     {"3.0 - 30", "900 / f\xC2\xB2", "180 / f\xC2\xB2"}, {"30 - 300", "1.0", "0.2"},
                                     {"300 - 1,500", "f / 300", "f / 1,500"}, {"1,500 - 100,000", "5", "1.0"}};
            for (auto& r : rows) {
                for (int i = 0; i < 3; i++) p.text(x[i], p.y + 10, r[i], 9);
                p.y += 12;
            }
            p.y += 4;
            p.para("Controlled limits apply to you and to members of your household who know about the exposure; uncontrolled "
                   "limits apply to everyone else (the public, neighbors).", 9);
        }
        p.heading("Formulas", 12);
        auto eq = [&](const Str& name, const Str& f) {
            p.need(18);
            p.text(Pdf::M + 8, p.y + 11, name, 10, HB);
            p.text(Pdf::M + 175, p.y + 11, f, 10.5);
            p.y += 17;
        };
        eq("Average power at antenna", "P = P_tx \xC3\x97 10^(-L/10) \xC3\x97 D_mode \xC3\x97 D_time");
        eq("Effective radiated power", "EIRP = P \xC3\x97 10^(G/10)");
        eq("Power density at distance R", "S = F \xC3\x97 EIRP / ({S}p{/} \xC3\x97 R\xC2\xB2)");
        eq("Minimum compliance distance", "R = {S}\xD6{/}( F \xC3\x97 EIRP / ({S}p{/} \xC3\x97 S_limit) )");
        eq("Exemption check (1.1307(b)(3))", "ERP = EIRP / 1.64, compared with the ERP allowed at R");
        p.para("Where: P_tx = transmitter output (W); L = feed line loss (dB); D_mode = mode duty cycle; D_time = share of the "
               "averaging time spent transmitting (6 minutes controlled, 30 minutes uncontrolled); G = antenna gain (dBi); "
               "F = 0.64 with ground reflection (OET 65: 2.56 / 4), 0.25 without (1 / 4); EIRP in mW; S and S_limit in mW/cm\xC2\xB2; "
               "R in cm (1 ft = 30.48 cm). For each band the frequency used is the one in the band that needs the largest distance.", 9);
        p.para("Exemption: under 47 CFR 1.1307(b)(3)(i)(C) no evaluation is required when the time-averaged ERP (W) is at most: "
               "1,920 R\xC2\xB2 (0.3-1.34 MHz); 3,450 R\xC2\xB2/f\xC2\xB2 (1.34-30 MHz); 3.83 R\xC2\xB2 (30-300 MHz); 0.0128 R\xC2\xB2 f (300-1,500 MHz); "
               "19.2 R\xC2\xB2 (1,500-100,000 MHz), with R the distance in meters to the closest place the public can be, "
               "and R at least {S}l{/}/2{S}p{/}. The evaluation below is done in either case.", 9);

        bool all_ok = true;
        for (size_t k = 0; k < used.size(); k++) {
            const Ant& a = ants_[used[k]];
            p.flush_page();
            p.heading("Antenna " + std::to_string(k + 1) + ": " + label_of(a), 15);
            kv("Model", a.model);
            kv("Type", a.type);
            kv("Height above ground", fnum(a.height) + " ft");
            kv("Longest size", fnum(ant_length(a)) + " ft" + (a.length > 0 ? "" : " (half wave on the lowest band)"));
            kv("Feed line", a.coax + (cable_loss_db(a.coax, 14, a.coax_ft) > 0 ? ", " + fnum(a.coax_ft) + " ft" : Str()));
            kv("Ground reflection", a.ground ? "included (F = 0.64)" : "not included (F = 0.25)");
            kv("Closest the public can get", a.public_ft > 0 ? fnum(a.public_ft) + " ft" : Str("not entered"));
            kv("Closest the household can get", a.house_ft > 0 ? fnum(a.house_ft) + " ft" : Str("not entered"));
            kv("Antenna location", a.placed ? u::fmt("%.6f, %.6f (latitude, longitude)", a.lat, a.lon) : Str("not placed"));
            p.y += 6;

            // inputs and results
            std::vector<const BandUse*> bs;
            for (auto& b : a.bands) if (b.on) bs.push_back(&b);
            {
                p.need(30);
                const char* h1[] = {"Band", "MHz", "TX W", "Mode", "Duty", "On/off min", "Gain dBi", "Loss dB"};
                const double x1[] = {0, 40, 92, 132, 210, 248, 305, 355};
                for (int i = 0; i < 8; i++) p.text(Pdf::M + x1[i], p.y + 9, h1[i], 8.5, HB);
                p.y += 13;
                for (auto* b : bs) {
                    Result r = calc(a, *b);
                    p.need(12);
                    Str v[] = {b->band, u::fmt("%g", b->mhz), u::fmt("%g", b->watts), RF_MODES[b->mode].short_name,
                               u::fmt("%.0f%%", r.duty * 100), std::to_string(b->tx) + " / " + std::to_string(b->rx),
                               u::fmt("%.2f", b->gain), u::fmt("%.2f", r.loss_db)};
                    for (int i = 0; i < 8; i++) p.text(Pdf::M + x1[i], p.y + 9, v[i], 8.5);
                    p.y += 11;
                }
                p.y += 8;
                p.need(30);
                const char* h2[] = {"Band", "Ctrl avg W", "Ctrl EIRP W", "Ctrl limit", "Ctrl ft", "Pub avg W", "Pub EIRP W", "Pub limit", "Pub ft", "Result"};
                const double x2[] = {0, 36, 84, 138, 184, 222, 270, 324, 370, 408};
                for (int i = 0; i < 10; i++) p.text(Pdf::M + x2[i], p.y + 9, h2[i], 8, HB);
                p.y += 13;
                for (auto* b : bs) {
                    Result r = calc(a, *b);
                    Str vd = verdict(r);
                    if (vd.rfind("Complies", 0) != 0) all_ok = false;
                    p.need(12);
                    Str v[] = {b->band, fnum(r.pc), fnum(r.eirp_c / 1000), ftxt(r.lim.c, 3), ftxt(r.rc_cm / 30.48, 1), fnum(r.pu),
                               fnum(r.eirp_u / 1000), ftxt(r.lim.u, 3), ftxt(r.ru_cm / 30.48, 1), vd};
                    for (int i = 0; i < 10; i++) {
                        if (i == 9 && vd.rfind("TOO", 0) == 0) p.color(0.75, 0, 0, true);
                        p.text(Pdf::M + x2[i], p.y + 9, v[i], 8, i == 9 ? HB : HV);
                        if (i == 9) p.color(0, 0, 0, true);
                    }
                    p.y += 11;
                }
                p.y += 6;
            }

            // the map
            double worst_c = 0, worst_u = 0;
            Str wc_band, wu_band;
            for (auto* b : bs) {
                Result r = calc(a, *b);
                if (r.rc_cm / 30.48 > worst_c) { worst_c = r.rc_cm / 30.48; wc_band = b->band; }
                if (r.ru_cm / 30.48 > worst_u) { worst_u = r.ru_cm / 30.48; wu_band = b->band; }
            }
            if (a.placed) {
                double feet = std::max(200.0, 1.1 * ant_length(a));
                const double side = 330;
                p.need(side + 60);
                p.text(Pdf::M, p.y + 11, "Map of the antenna location (" + u::commas((long long)std::lround(feet)) + " ft across, north up)", 11, HB);
                p.y += 18;
                double mx = Pdf::M, my = p.y;
                int img = photos[k].jpeg.empty() ? -1 : p.add_image(photos[k].jpeg);
                if (img >= 0) p.image(img, mx, my, side, side);
                else {
                    p.color(0.93, 0.93, 0.93, true);
                    p.rect(mx, my, side, side, true);
                    p.color(0.3, 0.3, 0.3, true);
                    p.text(mx + 12, my + 20, "Aerial photo not available (no internet, or outside the USA).", 9);
                    p.color(0, 0, 0, true);
                }
                double cx = mx + side / 2, cy = my + side / 2, k_pt = side / feet;
                p.clip(mx, my, side, side);
                if (a.public_ft > 0) { p.color(1, 1, 1, false); p.circle(cx, cy, a.public_ft * k_pt, false, 1.2, true); }
                p.color(0.85, 0.37, 0.05, false);
                p.circle(cx, cy, worst_u * k_pt, false, 2.2);
                p.color(0.12, 0.42, 0.85, false);
                p.circle(cx, cy, worst_c * k_pt, false, 2.2);
                p.color(1, 0.9, 0, true);
                p.circle(cx, cy, 3, true);
                p.color(0, 0, 0, false);
                p.circle(cx, cy, 3, false, 0.8);
                // scale bar and north
                p.color(1, 1, 1, true);
                p.rect(mx + 8, my + side - 26, 50 * k_pt + 46, 18, true);
                p.color(0, 0, 0, false);
                p.line(mx + 14, my + side - 14, mx + 14 + 50 * k_pt, my + side - 14, 2.5);
                p.color(0, 0, 0, true);
                p.text(mx + 18 + 50 * k_pt, my + side - 11, "50 ft", 8, HB);
                p.color(1, 1, 1, true);
                p.rect(mx + side - 26, my + 8, 18, 24, true);
                p.color(0, 0, 0, true);
                p.text(mx + side - 21, my + 20, "N", 10, HB);
                p.color(0, 0, 0, false);
                p.line(mx + side - 17, my + 22, mx + side - 17, my + 30, 1.5);
                p.unclip();
                p.color(0, 0, 0, false);
                p.rect(mx, my, side, side, false, 0.8);
                // legend beside the map
                double lx = mx + side + 14, ly = my + 4;
                auto leg = [&](double r, double g, double b2, bool dashed, const Str& t1, const Str& t2) {
                    p.color(r, g, b2, false);
                    p.line(lx, ly + 6, lx + 22, ly + 6, dashed ? 1.2 : 2.5, dashed);
                    p.color(0, 0, 0, true);
                    p.text(lx + 28, ly + 9, t1, 9, HB);
                    p.text(lx + 28, ly + 21, t2, 8.5);
                    ly += 34;
                };
                leg(0.12, 0.42, 0.85, false, "Controlled: " + ftxt(worst_c, 1) + " ft", "you and household (" + wc_band + ")");
                leg(0.85, 0.37, 0.05, false, "Uncontrolled: " + ftxt(worst_u, 1) + " ft", "the public (" + wu_band + ")");
                if (a.public_ft > 0) leg(0.55, 0.55, 0.55, true, "Public can get: " + fnum(a.public_ft) + " ft", "entered closest distance");
                p.color(1, 0.9, 0, true);
                p.circle(lx + 11, ly + 6, 4, true);
                p.color(0, 0, 0, false);
                p.circle(lx + 11, ly + 6, 4, false, 1);
                p.color(0, 0, 0, true);
                p.text(lx + 28, ly + 9, "Antenna", 9, HB);
                ly += 22;
                if (worst_u * k_pt < 6) { p.text(lx, ly + 9, "The circles are too small to", 8.5); p.text(lx, ly + 20, "see at this scale.", 8.5); ly += 26; }
                else if (worst_c * k_pt < 6) { p.text(lx, ly + 9, "The controlled circle is too", 8.5); p.text(lx, ly + 20, "small to see at this scale.", 8.5); ly += 26; }
                if (worst_u * 2 > feet) { p.text(lx, ly + 9, "The uncontrolled circle", 8.5); p.text(lx, ly + 20, "reaches past the map.", 8.5); ly += 26; }
                p.y = my + side + 6;
                p.para("Aerial photo: " + (photos[k].source.empty() ? Str("not available") : photos[k].source) + ". Circles are the largest "
                       "distances over the bands above. Height is not counted: the distances are measured from the antenna in any direction.", 8);
            }

            // worked out, band by band
            p.heading("Worked calculation for each band", 12);
            for (auto* b : bs) {
                Result r = calc(a, *b);
                double at_ant = b->watts * std::pow(10.0, -r.loss_db / 10);
                p.need(130);
                p.text(Pdf::M, p.y + 10, b->band + " at " + u::fmt("%g", b->mhz) + " MHz: " + u::fmt("%g", b->watts) + " W, " +
                                             RF_MODES[b->mode].name + ", " + std::to_string(b->tx) + " min on / " + std::to_string(b->rx) + " min off",
                       9.5, HB);
                p.y += 15;
                for (int env = 0; env < 2; env++) {
                    bool ctl = env == 0;
                    double tf = ctl ? r.tc : r.tu, pw = ctl ? r.pc : r.pu, ei = ctl ? r.eirp_c : r.eirp_u, lim = ctl ? r.lim.c : r.lim.u,
                           rc = ctl ? r.rc_cm : r.ru_cm;
                    Str lf = ctl ? r.lim.cf : r.lim.uf;
                    p.need(64);
                    p.text(Pdf::M + 8, p.y + 9, ctl ? "Controlled (6-minute average):" : "Uncontrolled (30-minute average):", 9, HI);
                    p.y += 13;
                    auto ln = [&](const Str& t) { p.need(12); p.text(Pdf::M + 20, p.y + 9, t, 9); p.y += 12; };
                    ln(u::fmt("P = %g \xC3\x97 10^(-%.2f/10) \xC3\x97 %.2f \xC3\x97 %.3f = %s W  (%s W at the antenna)", b->watts, r.loss_db, r.duty, tf,
                              fnum(pw).c_str(), fnum(at_ant).c_str()));
                    ln(u::fmt("EIRP = %s W \xC3\x97 10^(%.2f/10) = %s W = %s mW", fnum(pw).c_str(), b->gain, fnum(ei / 1000).c_str(), fnum(ei).c_str()));
                    ln("S_limit = " + lf + (lf.find('f') != Str::npos ? u::fmt(" = %s with f = %g", ftxt(lim, 4).c_str(), b->mhz) : Str()) + " mW/cm\xC2\xB2");
                    ln(u::fmt("R = {S}\xD6{/}( %.2f \xC3\x97 %s / ({S}p{/} \xC3\x97 %s) ) = %.1f cm = %.2f ft", r.f_ground, fnum(ei).c_str(),
                              ftxt(lim, 4).c_str(), rc, rc / 30.48));
                    p.y += 2;
                }
                if (r.public_known) {
                    Str how;
                    exempt_erp(b->mhz, r.r_m, &how);
                    Str t = u::fmt("Exemption: ERP = %s W / 1.64 = %s W; allowed at R = %.1f m: %s = %s W: ", fnum(r.eirp_u / 1000).c_str(),
                                   fnum(r.erp_w).c_str(), r.r_m, how.c_str(), fnum(r.exempt_w).c_str());
                    t += !r.exempt_applies ? "does not apply (R under {S}l{/}/2{S}p{/})" : r.exempt ? "exempt" : "not exempt (evaluated above)";
                    p.para(t, 8.5, HV, 8);
                }
                Str vd = verdict(r);
                p.para("Result: " + vd + (r.public_known ? u::fmt(" (public %.1f ft needed, %s ft available", r.ru_cm / 30.48, fnum(a.public_ft).c_str()) +
                                                               (r.house_known ? u::fmt("; household %.1f ft needed, %s ft available)", r.rc_cm / 30.48, fnum(a.house_ft).c_str()) : Str(")"))
                                                         : Str()),
                       9, HB, 8);
                p.y += 4;
            }
            if (ant_length(a) < 1.0) p.para("Note: this antenna can be less than 20 cm (8 in.) from a person. The method above does not apply there; "
                             "handheld radios are covered by their SAR certification.", 8.5, HI);
        }

        // statement
        p.flush_page();
        p.heading("Statement", 13);
        if (all_ok)
            p.para("I have evaluated the RF exposure from my amateur radio station as shown above. With the antennas, powers, modes and "
                   "operating times listed, the exposure at every place the public and my household can be is within the FCC limits "
                   "of 47 CFR 1.1310. I will evaluate the station again if I change it in a way that could increase exposure.", 10);
        else
            p.para("As entered, at least one band does not meet the FCC limits at the distances given (see the results marked TOO CLOSE, "
                   "or the missing public distance). The station must not be operated that way: lower the power, change the mode or "
                   "operating time, move the antenna, or keep people away, then evaluate again.", 10, HB);
        p.y += 30;
        p.need(60);
        p.line(Pdf::M, p.y, Pdf::M + 250, p.y);
        p.line(Pdf::M + 300, p.y, Pdf::M + 450, p.y);
        p.text(Pdf::M, p.y + 12, "Signature: " + u::get(s, "my_name") + (call.empty() ? "" : ", " + call), 9);
        p.text(Pdf::M + 300, p.y + 12, "Date", 9);
        p.y += 30;
        p.para("References: 47 CFR 1.1307, 1.1310, 97.13(c)(1); FCC OET Bulletin 65 and Supplement B; ARRL RF Exposure Calculator "
               "(www.arrl.org/rf-exposure-calculator).", 8);

        Str pdf = p.build();
        std::ofstream f(std::filesystem::path(u::W(path)), std::ios::binary);
        f.write(pdf.data(), (std::streamsize)pdf.size());
        f.close();
        if (!f) { error(this, "Could not write " + path); return; }
        if (!GetEnvironmentVariableW(L"HAMLOG_NO_OPEN", nullptr, 0))   // tests: not opened in the PDF viewer
            ShellExecuteW(nullptr, L"open", u::W(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        set_text(status_, "Saved " + path);
    }
};
RfWindow* RfWindow::g_win = nullptr;
}  // namespace

void open_rf_exposure(App* app) {
    if (auto* w = RfWindow::g_win) {
        if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
        SetForegroundWindow(w->hwnd);
        return;
    }
    RfWindow::g_win = new RfWindow(app);
}
