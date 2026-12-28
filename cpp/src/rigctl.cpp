// The commands behind the Rig Control window. A table names each thing a radio can tell or be told; the radio itself settles
// which of them it has: each is asked for once, and those it does not answer are left out. Only questions known to change
// nothing are asked (a bare "TX;" would transmit on a Kenwood, a bare 0B would clear a memory on an Icom).
//
// Kinds of value (enc). Icom: u1, u2 = 1 or 2 bytes of decimal digits; sw = u1, off/on; ant, rit, ref, span, tone, hl, tbw, mic,
// date, time, utc, off4, ip, text, rgb, edge, port: as Icom's CI-V reference guides give them. Others: a = digits of text,
// f = a fraction 0 to 1, w = a word or number as rigctld and flrig write it.
#include "rigctl.h"
#include <thread>
#include "bands.h"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <regex>

static const char* ICOM = R"X(
R||AF gain|14 01|u2|0|255|pct
R||RF gain|14 02|u2|0|255|pct
R||Squelch|14 03|u2|0|255|pct
R||Preamp|16 02|u1|0|3|0=Off,1=Preamp 1,2=Preamp 2
R||Attenuator|11|u1|0|45|ATT
R||RX antenna|12 00|sw
R||Antenna|12|ant|0|3|ANT
R||AGC|16 12|u1|0|3|AGC
R||AGC time|1A 04|u1|0|13|agct
R||Filter width|1A 03|u1|0|49|fw
R||Filter shape|16 56|u1|0|1|0=Sharp,1=Soft
R||Passband tuning 1|14 07|u2|0|255|mid
R||Passband tuning 2|14 08|u2|0|255|mid
R||IF shift|14 04|u2|0|255|mid
R||Noise blanker|16 22|sw
R||NB level|14 12|u2|0|255|pct
R||Noise reduction|16 40|sw
R||NR level|14 06|u2|0|255|pct
R||Auto notch|16 41|sw
R||Manual notch|16 48|sw
R||Notch position|14 0D|u2|0|255|mid
R||Notch width|16 57|u1|0|2|0=Wide,1=Mid,2=Narrow
R||Audio peak filter|16 32|u1|0|3|0=Off,1=Wide,2=Mid,3=Narrow
R||APF frequency|14 05|u2|0|255|apf
R||Twin peak filter|16 4F|sw
R||IP Plus|16 65|sw
R||Digi-Sel|16 4E|sw
R||Digi-Sel shift|14 13|u2|0|255|mid
R||RX antenna|16 53|sw
R||Dual watch|16 59|sw
R||Dial lock|16 50|sw
R||Tuning step|10|u1|0|14|STEP
R||Backlight|14 19|u2|0|255|pct
T||RF power|14 0A|u2|0|255|watts
T||Mic gain|14 0B|u2|0|255|pct
T||Drive gain|14 14|u2|0|255|pct
T||Speech compressor|16 44|sw
T||Compressor level|14 0E|u2|0|255|ten
T||TX bandwidth|16 58|u1|0|2|0=Wide,1=Mid,2=Narrow
T||Monitor|16 45|sw
T||Monitor level|14 15|u2|0|255|pct
T||VOX|16 46|sw
T||VOX gain|14 16|u2|0|255|pct
T||Anti-VOX|14 17|u2|0|255|pct
T||Antenna tuner|1C 01|u1|0|1|0=Off,1=On,2=Tuning
T||Split|0F|u1|0|1|0=Off,1=On,16=Simplex,17=Duplex -,18=Duplex +
T||RIT|21 01|sw
T||Delta TX|21 02|sw
T||RIT offset|21 00|rit|-9999|9999|hz
T||Transmit inhibit|16 66|sw
C||Break-in|16 47|u1|0|2|0=Off,1=Semi,2=Full
C||Break-in delay|14 0F|u2|0|255|dots
C||Key speed|14 0C|u2|0|255|wpm
C||CW pitch|14 09|u2|0|255|pitch
C||Repeater tone|16 42|sw
C||Tone squelch|16 43|sw
C||Repeater tone frequency|1B 00|tone
C||Squelch tone frequency|1B 01|tone
C||DTCS|16 4B|sw
M||S|15 02|u2|0|255|smeter
M||Power|15 11|u2|0|255|po
M||SWR|15 12|u2|0|255|swr
M||ALC|15 13|u2|0|255|alc
M||COMP|15 14|u2|0|255|comp
M||Volts|15 15|u2|0|255|vd
M||Amps|15 16|u2|0|255|id
M||Squelch open|15 01|sw||||O
M||Overload|15 07|sw||||O
)X";
static const char* ICOM_SCOPE = R"X(
S||Scope on the radio|27 10|sw
S||Mode|27 14 00|u1|0|3|0=Center,1=Fixed,2=Scroll, center,3=Scroll, fixed
S||Span|27 15 00|span|0|0|2500=+/- 2.5 kHz,5000=+/- 5 kHz,10000=+/- 10 kHz,25000=+/- 25 kHz,50000=+/- 50 kHz,100000=+/- 100 kHz,250000=+/- 250 kHz,500000=+/- 500 kHz
S||Edge|27 16 00|u1|1|4|1=Edge 1,2=Edge 2,3=Edge 3,4=Edge 4
S||Hold|27 17 00|sw
S||Ref|27 19 00|ref|-40|40|halfdb
S||Speed|27 1A 00|u1|0|2|0=Fast,1=Mid,2=Slow
)X";
// Asked for with two letters only, except where every radio in the list wants the receiver's 0 as well.
static const char* KENWOOD = R"X(
R||AF gain|AG0|a|0|255|pct
R||AF gain|AG|a|0|255|pct
R||RF gain|RG|a|0|255|pct
R||Squelch|SQ0|a|0|255|pct
R||Squelch|SQ|a|0|255|pct
R||Preamp|PA|a1|0|2|0=Off,1=On,2=On (2)
R||Attenuator|RA|a2|0|1|0=Off,1=On
R||AGC time|GT|a|0|20|num
R||AGC|GC|a1|0|3|0=Off,1=Slow,2=Mid or fast,3=Fast
R||Filter width|FW|a|0|9999|hz
R||High cut / width|SH|a|0|99|num
R||Low cut / shift|SL|a|0|99|num
R||Filter A/B|FL|a1|0|2|num|K
R||Noise blanker|NB|a1|0|3|0=Off,1=On (1),2=On (2),3=On (both)
R||NB level|NL|a|0|10|num
R||Noise reduction|NR|a1|0|2|0=Off,1=NR1,2=NR2
R||NR level|RL|a|0|10|num
R||Notch|NT|a1|0|3|0=Off,1=On (1),2=On (2),3=On (3)|K
R||Beat cancel|BC|a1|0|2|0=Off,1=On (1),2=On (2)
R||Antenna|AN|a1|1|2|1=Antenna 1,2=Antenna 2|K
R||Dial lock|LK|a1|0|1|0=Off,1=On|K
T||RF power|PC|a|1|200|W
T||Mic gain|MG|a|0|100|num
T||Speech processor|PR|a1|0|1|0=Off,1=On
T||Processor level, in|PL|a3|0|100|num|K
T||Monitor level|ML|a|0|20|num
T||VOX|VX|a1|0|1|0=Off,1=On
T||VOX gain|VG|a|0|9|num
T||VOX delay|VD|a|0|3000|ms
T||Antenna tuner|AC|a3|0|110|0=Off,110=On,10=On (transmit only),111=Tuning
T||Receive on|FR|a1|0|2|0=VFO A,1=VFO B,2=Memory
T||Transmit on|FT|a1|0|2|0=VFO A,1=VFO B,2=Memory
T||RIT|RT|a1|0|1|0=Off,1=On
T||XIT|XT|a1|0|1|0=Off,1=On
T||Data mode|DA|a1|0|1|0=Off,1=On
C||Break-in delay|SD|a|0|1000|ms
C||Key speed|KS|a|4|60|WPM
C||Repeater tone|TO|a1|0|1|0=Off,1=On
C||Repeater tone number|TN|a|0|42|num
C||Tone squelch|CT|a1|0|1|0=Off,1=On
C||Squelch tone number|CN|a|0|42|num
M||S / power|SM0|a|0|30|bar
M||S / power|SM|a|0|30|bar
M||Busy|BY|a1|0|1|0=Off,1=On|O
)X";
static const char* TS890 = R"X(
R||AF gain|AG|a|0|255|pct
R||RF gain|RG|a|0|255|pct
R||Squelch|SQ|a|0|255|pct
R||Preamp|PA|a1|0|2|0=Off,1=Preamp 1,2=Preamp 2
R||Attenuator|RA|a1|0|3|0=Off,1=6 dB,2=12 dB,3=18 dB
R||AGC|GC|a1|0|3|0=Off,1=Slow,2=Mid,3=Fast
R||AGC time|GT|a|0|20|num
R||Noise blanker 1|NB1|a1|0|1|0=Off,1=On
R||Noise blanker 2|NB2|a1|0|1|0=Off,1=On
R||NB level|NL|a|0|10|num
R||Noise reduction|NR|a1|0|2|0=Off,1=NR1,2=NR2
R||NR level|RL|a|1|10|num
R||Dial lock|LK|a1|0|1|0=Off,1=On
T||RF power|PC|a|5|100|W
T||Mic gain|MG|a|0|100|num
T||Speech processor|PR0|a1|0|1|0=Off,1=On
T||Processor level|PL|a3|0|100|num|K
T||Monitor|MO0|a1|0|1|0=Off,1=On
T||Monitor level|ML|a|0|20|num
T||VOX|VX|a1|0|1|0=Off,1=On
T||Antenna tuner|AC|a3|0|110|0=Off,110=On,10=On (transmit only),111=Tuning
T||Split|TB|a1|0|1|0=Off,1=On
T||RIT|RT|a1|0|1|0=Off,1=On
T||XIT|XT|a1|0|1|0=Off,1=On
C||Break-in|BI|a1|0|1|0=Off,1=On
C||Break-in delay|SD|a|0|1000|ms
C||Key speed|KS|a|4|60|WPM
C||Repeater tone|TO|a1|0|1|0=Off,1=On
C||Repeater tone number|TN|a|0|42|num
C||Tone squelch|CT|a1|0|1|0=Off,1=On
C||Squelch tone number|CN|a|0|41|num
M||S / power|SM|a|0|70|bar
M||Busy|BY|a1|0|1|0=Off,1=On|O
)X";
static const char* ELECRAFT = R"X(
R||AF gain|AG|a|0|255|pct
R||RF gain|RG|a|0|250|pct
R||Squelch|SQ|a|0|29|num
R||Preamp|PA|a1|0|1|0=Off,1=On
R||Attenuator|RA|a2|0|10|0=Off,10=10 dB
R||AGC|GT|a3|2|4|2=Fast,4=Slow|K
R||Filter width|BW|a|0|400|hz10
R||Noise blanker|NB|a1|0|1|0=Off,1=On
R||Antenna|AN|a1|1|2|1=Antenna 1,2=Antenna 2
R||Dial lock|LK|a1|0|1|0=Off,1=On
T||RF power|PC|a3|0|110|W|K
T||Mic gain|MG|a|0|60|num
T||Compression|CP|a|0|40|num
T||Monitor level|ML|a|0|60|num
T||VOX|VX|a1|0|1|0=Off,1=On|O
T||Split|FT|a1|0|1|0=Off,1=On
T||RIT|RT|a1|0|1|0=Off,1=On
T||XIT|XT|a1|0|1|0=Off,1=On
C||Key speed|KS|a|8|50|WPM
C||CW pitch|CW|a|30|80|hz10
C||Break-in delay|SD|a|0|255|num
M||S|SM|a|0|21|bar
M||Transmitting|TQ|a1|0|1|0=Off,1=On|O
)X";
static const char* YAESU = R"X(
R||AF gain|AG0|a|0|255|pct
R||RF gain|RG0|a|0|255|pct
R||Squelch|SQ0|a|0|100|num
R||Preamp|PA0|a1|0|2|0=IPO,1=Amp 1,2=Amp 2
R||Attenuator|RA0|a1|0|3|0=Off,1=6 dB,2=12 dB,3=18 dB
R||AGC|GT0|a1|0|4|0=Off,1=Fast,2=Mid,3=Slow,4=Auto,5=Auto (mid),6=Auto (slow)
R||Filter width|SH0|a|0|23|num
R||Narrow|NA0|a1|0|1|0=Off,1=On
R||IF shift|IS0|sg|-1200|1200|hz
R||Noise blanker|NB0|a1|0|1|0=Off,1=On
R||NB level|NL0|a|0|10|num
R||Noise reduction|NR0|a1|0|1|0=Off,1=On
R||NR level|RL0|a|1|15|num
R||Auto notch|BC0|a1|0|1|0=Off,1=On
R||Manual notch|BP00|a|0|1|0=Off,1=On
R||Notch position|BP01|a|1|320|hz10
R||Antenna|AN0|a1|1|3|1=Antenna 1,2=Antenna 2,3=Antenna 3|K
R||Dial lock|LK|a1|0|1|0=Off,1=On
T||RF power|PC|a|5|200|W
T||Mic gain|MG|a|0|100|num
T||Processor level|PL|a|0|100|num
T||Processor|PR0|a1|0|2|0=0,1=1,2=2
T||Parametric mic EQ|PR1|a1|0|2|0=0,1=1,2=2
T||Monitor|ML0|a|0|1|0=Off,1=On
T||Monitor level|ML1|a|0|100|num
T||VOX|VX|a1|0|1|0=Off,1=On
T||VOX gain|VG|a|0|100|num
T||VOX delay|VD|a|0|3000|num
T||Antenna tuner|AC|a3|0|1|0=Off,1=On,2=Tuning
T||Split|ST|a1|0|1|0=Off,1=On
T||Transmit on|FT|a1|0|1|0=Main or VFO A,1=Sub or VFO B|O
T||RIT|RT|a1|0|1|0=Off,1=On
T||XIT|XT|a1|0|1|0=Off,1=On
C||Break-in|BI|a1|0|1|0=Off,1=On
C||Break-in delay|SD|a|0|3000|num
C||Key speed|KS|a|4|60|WPM
C||CW pitch|KP|a|0|75|kp
C||Tone|CT0|a1|0|4|0=Off,1=Encode and decode,2=Encode,3=DCS,4=DCS encode
C||Tone number|CN00|a|0|49|num
M||S|SM0|a3|0|255|bar
M||COMP|RM3|a3|0|255|bar
M||ALC|RM4|a3|0|255|bar
M||Power|RM5|a3|0|255|bar
M||SWR|RM6|a3|0|255|bar
M||Amps|RM7|a3|0|255|bar
M||Volts|RM8|a3|0|255|bar
M||Busy|BY|a1|0|1|0=Off,1=On|O
)X";
static const char* FT710 = R"X(
U|Modulation|SSB source|EX010114|a1|0|3|0=MIC,1=USB,2=Rear,3=Auto
U|Modulation|SSB USB level|EX010115|a|0|100|num
U|Modulation|SSB rear level|EX010116|a|0|100|num
U|Modulation|AM source|EX010214|a1|0|3|0=MIC,1=USB,2=Rear,3=Auto
U|Modulation|AM USB level|EX010215|a|0|100|num
U|Modulation|AM rear level|EX010216|a|0|100|num
U|Modulation|FM source|EX010313|a1|0|3|0=MIC,1=USB,2=Rear,3=Auto
U|Modulation|FM USB level|EX010315|a|0|100|num
U|Modulation|FM rear level|EX010316|a|0|100|num
U|Modulation|Data source|EX010414|a1|0|3|0=MIC,1=USB,2=Rear,3=Auto
U|Modulation|Data USB level|EX010415|a|0|100|num
U|Modulation|Data rear level|EX010416|a|0|100|num
)X";
static const char* RIGCTLD = R"X(
R||AF gain|l AF|f|0|100|pct
R||RF gain|l RF|f|0|100|pct
R||Squelch|l SQL|f|0|100|pct
R||Preamp|l PREAMP|w|0|40|dB
R||Attenuator|l ATT|w|0|45|dB
R||AGC|l AGC|w|0|6|0=Off,1=Superfast,2=Fast,3=Slow,4=User,5=Medium,6=Auto
R||IF shift|l IF|w|-1200|1200|hz
R||Passband tuning in|l PBT_IN|f|0|100|pct
R||Passband tuning out|l PBT_OUT|f|0|100|pct
R||Noise blanker|u NB|w|0|1|0=Off,1=On
R||Noise reduction|u NR|w|0|1|0=Off,1=On
R||NR level|l NR|f|0|100|pct
R||Auto notch|u ANF|w|0|1|0=Off,1=On
R||Manual notch|u MN|w|0|1|0=Off,1=On
R||Notch frequency|l NOTCHF|w|0|4000|hz
R||Audio peak filter|u APF|w|0|1|0=Off,1=On
R||Dial lock|u LOCK|w|0|1|0=Off,1=On
T||RF power|l RFPOWER|f|0|100|frwatts
T||Mic gain|l MICGAIN|f|0|100|pct
T||Speech compressor|u COMP|w|0|1|0=Off,1=On
T||Compressor level|l COMP|f|0|100|pct
T||Monitor|u MON|w|0|1|0=Off,1=On
T||Monitor level|l MONITOR_GAIN|f|0|100|pct
T||VOX|u VOX|w|0|1|0=Off,1=On
T||VOX gain|l VOXGAIN|f|0|100|pct
T||Anti-VOX|l ANTIVOX|f|0|100|pct
T||Antenna tuner|u TUNER|w|0|1|0=Off,1=On,2=Tuning
T||RIT offset|j|w|-9999|9999|hz
T||XIT offset|z|w|-9999|9999|hz
C||Semi break-in|u SBKIN|w|0|1|0=Off,1=On
C||Full break-in|u FBKIN|w|0|1|0=Off,1=On
C||Key speed|l KEYSPD|w|4|60|WPM
C||CW pitch|l CWPITCH|w|300|1050|hz
C||Repeater tone|u TONE|w|0|1|0=Off,1=On
C||Tone squelch|u TSQL|w|0|1|0=Off,1=On
M||S|l STRENGTH|w|-54|60|db9
M||Power|l RFPOWER_METER|f|0|100|bar
M||SWR|l SWR|w1|10|50|swr10
M||ALC|l ALC|f|0|100|bar
)X";
static const char* FLRIG = R"X(
R||Volume|rig.get_volume|w|0|100|num
R||RF gain|rig.get_rfgain|w|0|100|num
R||Notch|rig.get_notch|w|0|4000|num
T||RF power|rig.get_power|w|0|200|W
T||Mic gain|rig.get_micgain|w|0|100|num
T||Split|rig.get_split|w|0|1|0=Off,1=On
M||S|rig.get_smeter|w|0|100|bar
M||Power|rig.get_pwrmeter|w|0|100|bar
M||SWR|rig.get_swrmeter|w|0|100|bar
)X";
static const char* YAESU5 = R"X(
M||S|E7|y5s|0|15|bar||
)X";

static const double TONES[] = {67.0, 69.3, 71.9, 74.4, 77.0, 79.7, 82.5, 85.4, 88.5, 91.5, 94.8, 97.4, 100.0, 103.5, 107.2, 110.9, 114.8, 118.8, 123.0, 127.3,
    131.8, 136.5, 141.3, 146.2, 151.4, 156.7, 159.8, 162.2, 165.5, 167.9, 171.3, 173.8, 177.3, 179.9, 183.5, 186.2, 189.9, 192.8, 196.6, 199.5, 203.5, 206.5,
    210.7, 218.1, 225.7, 229.1, 233.6, 241.8, 250.3, 254.1};
static const std::set<Str> TEXTS = {"hl", "date", "time", "utc", "off4", "ip", "text", "rgb", "edge"};
static const std::set<Str> SCALES = {"pct", "pct1", "watts", "mid", "apf", "pitch", "wpm", "dots", "ten", "num", "plus1", "tone5", "tenth", "ratio", "fw", "agct", "sec", "db",
    "dB", "hz", "hz10", "ms", "W", "WPM", "halfdb", "smeter", "po", "swr", "alc", "comp", "vd", "id", "bar", "kp", "frwatts", "db9", "swr10", ""};
bool RigItem::is_text() const { return TEXTS.count(enc) > 0; }
Str rig_hex(const Str& b) { Str s; for (unsigned char c : b) s += (s.empty() ? "" : " ") + u::fmt("%02X", c); return s; }

static std::vector<std::pair<int, Str>> parse_choices(const Str& s) {   // "0=Off,1=On"; a comma inside a name is kept
    std::vector<std::pair<int, Str>> out;
    for (auto& p : u::split(s, ',')) {
        size_t e = p.find('=');
        auto n = e == Str::npos ? std::nullopt : u::to_int(p.substr(0, e));
        if (n) out.push_back({(int)*n, p.substr(e + 1)});
        else if (!out.empty()) out.back().second += "," + p;
    }
    return out;
}
void RigCommands::add(const Str& table) {
    for (auto& line : u::split(table, '\n')) {
        if (u::trim(line).empty()) continue;
        auto f = u::split(line, '|');
        f.resize(9);
        RigItem it;
        it.tab = f[0]; it.group = f[1]; it.name = f[2]; it.get = f[3]; it.enc = f[4];
        it.lo = (int)u::to_int(f[5]).value_or(0);
        it.hi = (int)u::to_int(f[6]).value_or(0);
        Str sc = f[7];
        for (char c : f[8]) it.flags |= c == 'L' ? RigItem::LOCK : c == 'O' ? RigItem::RO : c == 'K' ? RigItem::KEEP : 0;
        if (it.tab == "M") it.flags |= RigItem::RO;
        if (it.enc == "sw") { it.enc = "u1"; it.hi = 1; sc = "0=Off,1=On"; }
        if (it.enc.size() == 2 && it.enc[0] == 'a' && it.enc[1] >= '1' && it.enc[1] <= '9') { it.width = it.enc[1] - '0'; it.enc = "a"; }
        if (it.enc == "tbw") {   // tens: the upper edge, units: the lower one
            it.enc = "u1"; it.hi = 35; sc.clear();
            static const int L[] = {100, 120, 150, 200, 300, 500}, H[] = {2500, 2700, 2800, 2900};
            for (int h = 0; h < 4; h++) for (int l = 0; l < 6; l++) it.choices.push_back({h * 10 + l, u::fmt("%d - %d Hz", L[l], H[h])});
        }
        if (it.enc == "mic") {
            it.enc = "u1"; it.hi = 19;
            sc = "0=None,1=Up,2=Down,3=Up (kHz),4=Down (kHz),5=XFC,6=VFO/memory,7=Band up,8=Band down,9=Speech,10=Mode,11=Memory 1,12=Memory 2,13=Memory 3,14=Memory 4,15=Tuning step,16=Memo pad,17=Split,18=A/B,19=Tuner";
        }
        if (it.enc == "tone") for (double t : TONES) it.choices.push_back({(int)std::lround(t * 10), u::fmt("%.1f Hz", t)});
        if (sc == "AGC") {   // the numbers mean different things on a few radios
            Str m = model;
            sc = u::contains(m, "7410") || u::contains(m, "746") ? "0=Off,1=Slow,2=Mid,3=Fast" : u::contains(m, "7200") ? "0=Off,1=Fast,2=Slow" : "0=Off,1=Fast,2=Mid,3=Slow";
        } else if (sc == "ATT") {
            Str m = model;
            sc = u::contains(m, "7760") ? "0=Off,6=6 dB,12=12 dB,18=18 dB,24=24 dB,30=30 dB,36=36 dB,45=45 dB"
               : u::contains(m, "785") || u::contains(m, "7800") ? "0=Off,3=3 dB,6=6 dB,9=9 dB,12=12 dB,15=15 dB,18=18 dB,21=21 dB"
               : u::contains(m, "7610") || u::contains(m, "7600") || u::contains(m, "7700") || u::contains(m, "7410") || u::contains(m, "PROIII") ? "0=Off,6=6 dB,12=12 dB,18=18 dB"
               : u::contains(m, "756PRO") ? "0=Off,6=6 dB,12=12 dB,18=18 dB,20=20 dB" : u::contains(m, "IC-7000") ? "0=Off,12=12 dB" : u::contains(m, "9700") ? "0=Off,10=10 dB"
               : u::contains(m, "R8600") || u::contains(m, "R9000") ? "0=Off,10=10 dB,20=20 dB,30=30 dB" : "0=Off,20=20 dB";
        } else if (sc == "STEP") {
            sc = u::contains(model, "7300") ? "0=Off (1 or 10 Hz),1=0.1 kHz,2=1 kHz,3=5 kHz,4=9 kHz,5=10 kHz,6=12.5 kHz,7=20 kHz,8=25 kHz" : "num";
        }
        if (!SCALES.count(sc) && sc != "ANT") it.choices = parse_choices(sc);
        else it.scale = sc;
        items.push_back(it);
    }
}
Str RigCommands::bytes(const Str& hex) const {
    Str out;
    Str h;
    for (char c : hex) if (isxdigit((unsigned char)c)) h += c;
    if (h.size() % 2) throw CatError("write whole bytes, two characters each");
    for (size_t i = 0; i < h.size(); i += 2) out += (char)strtol(h.substr(i, 2).c_str(), nullptr, 16);
    return out;
}
// What each radio of the list has: modes, bands, preamps, attenuator steps, antennas (from Hamlib, https://hamlib.github.io, checked by hand).
// modes: C CW, c CW-R, A AM, F FM, T RTTY, t RTTY-R, D the data modes, d only LSB-D and USB-D, W WFM, P PSK, V DV, G DD, S synchronous AM, X the
// digital ones of the R8600, 4 C4FM. bands: H 160 to 10 m, h 80 to 10 m, 1 only 10 m, 6 6 m, 2 2 m, 7 70 cm, 3 23 cm, 5 13 and 6 cm.
// pre: 1 = one preamp, 0 = as the list of the make has it. att: -1 as the list has it. ants: -1 as it is, 0 none. no: K the computer cannot send CW, U no tuner.
struct Limits { const char *radio, *modes, *bands; int pre, att, ants; const char* no; };
static const Limits LIMITS[] = {
    {"Icom IC-7300MKII", "CcAFTtD", "H6", 2, -1, -1, ""}, {"Icom IC-7300", "CcAFTtD", "H6", 2, -1, -1, ""}, {"Icom IC-705", "CcAFTtDWV", "H627", 2, -1, -1, ""},
    {"Icom IC-7610", "CcAFTtDP", "H6", 2, -1, -1, ""}, {"Icom IC-7760", "CcAFTtDP", "H6", 2, -1, -1, ""}, {"Icom IC-7851 / IC-7850", "CcAFTtDP", "H6", 2, -1, -1, ""},
    {"Icom IC-7800", "CcAFTtDP", "H6", 2, -1, -1, ""}, {"Icom IC-7700", "CcAFTtDP", "H6", 2, -1, -1, ""}, {"Icom IC-7600", "CcAFTtDP", "H6", 2, -1, -1, ""},
    {"Icom IC-7410", "CcAFTtD", "H6", 2, -1, -1, ""}, {"Icom IC-7200", "CcATtd", "H6", 1, -1, -1, ""}, {"Icom IC-7100", "CcAFTtDWV", "H627", 2, -1, -1, ""},
    {"Icom IC-7000", "CcAFTtDW", "H627", 1, -1, -1, ""}, {"Icom IC-9700", "CcAFTtDVG", "273", 2, -1, -1, "U"}, {"Icom IC-905", "CcAFTtDWV", "2735", 2, -1, -1, "U"},
    {"Icom IC-9100", "CcAFTtDV", "H6273", 2, -1, -1, ""}, {"Icom IC-910H", "CF", "273", 1, -1, -1, "KU"}, {"Icom IC-746PRO / IC-7400", "CcAFTtD", "H62", 2, -1, -1, "K"},
    {"Icom IC-746", "CcAFTt", "H62", 2, -1, -1, "K"}, {"Icom IC-756PROIII", "CcAFTtD", "H6", 2, -1, -1, "K"}, {"Icom IC-756PROII", "CcAFTtD", "H6", 2, -1, -1, "K"},
    {"Icom IC-756PRO", "CcAFTtD", "H6", 2, -1, -1, "K"}, {"Icom IC-756", "CcAFTt", "H6", 2, -1, -1, "K"}, {"Icom IC-718", "CcATt", "H", 1, -1, -1, "KU"},
    {"Icom IC-703 / IC-703Plus", "CcAFTt", "H6", 2, -1, -1, "K"}, {"Icom IC-706MKIIG", "CAFTW", "H627", 1, -1, -1, "KU"}, {"Icom IC-706MKII", "CAFTW", "H62", 1, -1, -1, "KU"},
    {"Icom IC-706", "CAFTW", "H62", 1, -1, -1, "KU"}, {"Icom IC-775", "CAFT", "H", 2, -1, -1, "KU"}, {"Icom IC-781", "CAFT", "H", 2, -1, -1, "KU"},
    {"Icom IC-765", "CAFT", "H", 2, -1, -1, "KU"}, {"Icom IC-761", "CAFT", "H", 2, -1, -1, "KU"}, {"Icom IC-751A", "CAFT", "H", 2, -1, -1, "KU"},
    {"Icom IC-738", "CAF", "H", 2, -1, -1, "KU"}, {"Icom IC-737", "CAF", "H", 2, -1, -1, "KU"}, {"Icom IC-736", "CAF", "H6", 2, -1, -1, "KU"},
    {"Icom IC-735", "CAF", "H", 2, -1, -1, "KU"}, {"Icom IC-729", "CAF", "H6", 2, -1, -1, "KU"}, {"Icom IC-728", "CAF", "H", 2, -1, -1, "KU"},
    {"Icom IC-726", "CAF", "H6", 2, -1, -1, "KU"}, {"Icom IC-725", "CAF", "H", 2, -1, -1, "KU"}, {"Icom IC-707", "CAF", "H", 2, -1, -1, "KU"},
    {"Icom IC-821H", "CF", "27", 2, -1, -1, "KU"}, {"Icom IC-820H", "CF", "27", 2, -1, -1, "KU"}, {"Icom IC-970", "CF", "273", 2, -1, -1, "KU"},
    {"Icom IC-275", "CF", "2", 2, -1, -1, "KU"}, {"Icom IC-475", "CF", "7", 2, -1, -1, "KU"}, {"Icom IC-575", "CAF", "16", 2, -1, -1, "KU"},
    {"Icom IC-R8600 (receiver)", "CcAFTtWSXV", "H6273", 1, -1, -1, ""}, {"Icom IC-R75 (receiver)", "CcAFTtS", "H6", 2, -1, -1, ""},
    {"Icom IC-R9000 (receiver)", "CAFTW", "H6273", 2, -1, -1, ""}, {"Icom IC-R7100 (receiver)", "AFW", "16273", 2, -1, -1, ""}, {"Icom IC-R7000 (receiver)", "AFW", "16273", 2, -1, -1, ""},
    {"Xiegu G90 (CI-V)", "CcAFd", "H", 1, -1, -1, "K"}, {"Xiegu X6100 (CI-V)", "CcAFTtdW", "H6", 1, -1, -1, "K"}, {"Xiegu X6200 (CI-V)", "CcAFTtdW", "H6", 1, -1, -1, "K"},
    {"Xiegu X5105 (CI-V)", "CcAFTtdW", "H6", 1, -1, -1, "K"},
    {"Kenwood TS-890S", "CcAFTt", "H6", 0, -1, -1, ""}, {"Kenwood TS-990S", "CcAFTt", "H6", 0, -1, 4, ""}, {"Kenwood TS-590SG", "CcAFTt", "H6", 1, -1, -1, ""},
    {"Kenwood TS-590S", "CcAFTt", "H6", 1, -1, -1, ""}, {"Kenwood TS-480", "CcAFTt", "H6", 1, -1, -1, ""}, {"Kenwood TS-2000", "CcAFTt", "H6273", 1, -1, -1, ""},
    {"Kenwood TS-870S", "CcAFTt", "H", 1, 18, -1, ""}, {"Kenwood TS-570", "CcAFTt", "H6", 1, -1, -1, ""},
    {"Kenwood TS-50 / TS-450 / TS-690 / TS-850 / TS-950", "CcAFTt", "H6", 1, -1, -1, "K"},
    {"Elecraft K4", "CcAFTt", "H6", 3, 15, 4, ""}, {"Elecraft K3 / K3S", "CcAFTt", "H6", 2, 15, -1, ""}, {"Elecraft KX3", "CcAFTt", "H62", 1, -1, -1, ""},
    {"Elecraft KX2", "CcAFTt", "h", 1, -1, 0, ""}, {"Elecraft K2", "CcTt", "H", 1, -1, -1, ""},
    {"FlexRadio (SmartSDR CAT)", "CcAFTt", "H62", 0, -1, -1, "U"}, {"QRP Labs QDX / QMX / QCX-mini", "CcATt", "H6", 0, -1, 0, "U"}, {"Lab599 Discovery TX-500", "CcAFTt", "H6", 1, -1, 0, "U"},
    {"Expert Electronics SunSDR (ExpertSDR CAT)", "CcAFTt", "H62", 0, -1, -1, ""}, {"Apache ANAN / Thetis / PowerSDR (CAT)", "CcAFTt", "H62", 0, -1, -1, ""},
    {"Yaesu FTDX101D / FTDX101MP", "CcAFTtDP", "H6", 0, -1, 3, ""}, {"Yaesu FTDX10", "CcAFTtDP", "H6", 0, -1, 0, ""}, {"Yaesu FT-710", "CcAFTtDP", "H6", 0, -1, 0, ""},
    {"Yaesu FT-991 / FT-991A", "CcAFTtD4", "H627", 0, 12, 0, ""}, {"Yaesu FT-891", "CcAFTtd", "H6", 1, 12, 0, ""}, {"Yaesu FTDX3000", "CcAFTtD", "H6", 0, -1, 3, ""},
    {"Yaesu FTDX1200", "CcAFTtD", "H6", 0, -1, 2, ""}, {"Yaesu FTDX5000", "CcAFTtD", "H6", 0, -1, 4, ""}, {"Yaesu FT-950", "CcAFTtD", "H6", 0, -1, 2, ""},
    {"Yaesu FT-2000", "CcAFTtD", "H6", 0, -1, 2, ""}, {"Yaesu FT-450 / FT-450D", "CcAFTtD", "H6", 1, 20, 0, ""},
    {"Yaesu FT-817 / FT-817ND / FT-818", "", "H627", 0, -1, -1, ""}, {"Yaesu FT-857 / FT-857D", "", "H627", 0, -1, -1, ""}, {"Yaesu FT-897 / FT-897D", "", "H627", 0, -1, -1, ""}};
void RigCommands::limit() {
    bands = {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m", "2m", "70cm", "23cm"};   // flrig, rigctld and the generic ones
    const Limits* l = nullptr;
    for (auto& x : LIMITS) if (model == x.radio) l = &x;
    if (!l) return;
    auto has = [](const char* s, char c) { return strchr(s, c) != nullptr; };
    StrVec b;
    for (auto& [name, c] : std::vector<std::pair<Str, const char*>>{{"160m", "H"}, {"80m", "Hh"}, {"60m", "Hh"}, {"40m", "Hh"}, {"30m", "Hh"}, {"20m", "Hh"}, {"17m", "Hh"}, {"15m", "Hh"},
             {"12m", "Hh"}, {"10m", "Hh1"}, {"6m", "6"}, {"2m", "2"}, {"70cm", "7"}, {"23cm", "3"}, {"13cm", "5"}, {"6cm", "5"}})
        for (const char* p = c; *p; p++) if (has(l->bands, *p)) { b.push_back(name); break; }
    bands = b;
    if (*l->modes) {
        modes = {"LSB", "USB"};
        for (auto& [c, list] : std::vector<std::pair<char, StrVec>>{{'C', {"CW"}}, {'c', {"CW-R"}}, {'A', {"AM"}}, {'S', {"S-AM"}}, {'F', {"FM"}}, {'W', {"WFM"}}, {'T', {"RTTY"}}, {'t', {"RTTY-R"}},
                 {'d', {"LSB-D", "USB-D"}}, {'D', kind == "icom" ? StrVec{"LSB-D", "USB-D", "AM-D", "FM-D"} : StrVec{"LSB-D", "USB-D", "FM-D"}},
                 {'P', kind == "icom" ? StrVec{"PSK", "PSK-R"} : StrVec{"PSK"}}, {'4', {"C4FM"}}, {'V', {"DV"}}, {'G', {"DD"}}, {'X', {"P25", "dPMR", "NXDN-VN", "NXDN-N", "DCR"}}})
            if (has(l->modes, c)) modes.insert(modes.end(), list.begin(), list.end());
    }
    std::vector<RigItem> keep;
    for (auto& it : items) {
        if (it.tab == "R" && it.name == "Preamp" && l->pre) {
            if (l->pre == 1) it.choices = {{0, kind == "yaesu" ? "IPO" : "Off"}, {1, "On"}};
            else if (kind == "kenwood") { it.choices.clear(); for (int i = 0; i <= l->pre; i++) it.choices.push_back({i, i ? "Preamp " + std::to_string(i) : Str("Off")}); }
            it.hi = it.choices.back().first;
        }
        if (it.tab == "R" && it.name == "Attenuator" && l->att > 0) {
            if (kind == "yaesu") it.choices = {{0, "Off"}, {1, std::to_string(l->att) + " dB"}};
            else if (l->att == 18) it.choices = {{0, "Off"}, {1, "6 dB"}, {2, "12 dB"}, {3, "18 dB"}};
            else it.choices = {{0, "Off"}, {5, "5 dB"}, {10, "10 dB"}, {15, "15 dB"}};
            it.hi = it.choices.back().first;
        }
        if (it.tab == "R" && it.name == "Antenna" && l->ants >= 0) {
            if (!l->ants) continue;
            it.choices.clear();
            for (int i = 1; i <= l->ants; i++) it.choices.push_back({i, "Antenna " + std::to_string(i)});
            it.hi = l->ants;
        }
        keep.push_back(it);
    }
    items = keep;
    if (has(l->no, 'K')) has_cw = false;
    if (has(l->no, 'U')) has_tune = false;
}
RigCommands::RigCommands(const Str& m, const Str& k, int mp) : kind(k), model(m), max_power(mp > 0 ? mp : 100) {
    bool rx = u::contains(m, "(receiver)");
    if (k == "icom") {
        const RigModelData* d = nullptr;
        for (auto& x : RIG_MODEL_DATA) if (m == x.radio) d = &x;
        add(ICOM);
        std::vector<RigItem> keep;
        StrVec ants = d ? u::split(d->ants, ',', true) : StrVec();
        for (auto& it : items) {
            if (it.name == "Antenna") {   // only where it is known that 12 names the antenna
                if (ants.empty()) continue;
                it.scale.clear();
                for (size_t i = 0; i < ants.size(); i++) it.choices.push_back({(int)i, ants[i]});
                it.hi = (int)ants.size() - 1;
            }
            if (it.get == "12 00" && !u::contains(m, "7300MKII")) continue;
            keep.push_back(it);
        }
        items = keep;
        scope = d && d->scope;
        if (scope) add(ICOM_SCOPE);
        auto menu = [&](const Str& t) {
            Str x;
            for (auto& l : u::split(t, '\n')) {
                auto f = u::split(l, '|');
                if (f.size() < 4) continue;
                f[2] = "1A 05 " + f[2].substr(0, 2) + " " + f[2].substr(2);
                x += "U|" + u::join(f, "|") + "\n";
            }
            add(x);
        };
        if (u::contains(m, "7300MKII")) {
            menu(IC7300MK2_MENU);
            static const char* R[] = {"0.03 - 1.6", "1.6 - 2", "2 - 6", "6 - 8", "8 - 11", "11 - 15", "15 - 20", "20 - 22", "22 - 26", "26 - 30", "30 - 45", "45 - 60", "60 - 74.8"};
            Str x;
            for (int i = 0; i < 52; i++) x += u::fmt("Scope edges|%s MHz, edge %d|%04d|edge\n", R[i / 4], i % 4 + 1, 152 + i);
            menu(x);
        } else if (d) menu(d->menu);
        if (d) { memfmt_ = d->memfmt; mem_lo = d->mem_lo; mem_hi = d->mem_hi; mem_groups = d->mem_groups > 1 ? d->mem_groups : 0; mem_write = !memfmt_.empty(); }
        modes = {"LSB", "USB", "CW", "CW-R", "AM", "FM", "RTTY", "RTTY-R", "LSB-D", "USB-D", "AM-D", "FM-D"};
        has_filter = true;
        has_cw = has_tune = !rx;
    } else if (k == "kenwood") {
        bool el = u::contains(m, "Elecraft"), t8 = u::contains(m, "TS-890");
        add(el ? ELECRAFT : t8 ? TS890 : KENWOOD);
        modes = {"LSB", "USB", "CW", "CW-R", "AM", "FM", "RTTY", "RTTY-R"};
        if (!el) { mem_hi = t8 || u::contains(m, "590") || u::contains(m, "480") || u::contains(m, "2000") || u::contains(m, "Generic") ? 99 : 0; }
        has_cw = true;
        has_tune = !el;
    } else if (k == "yaesu") {
        add(YAESU);
        if (u::contains(m, "FT-710")) add(FT710);
        modes = {"LSB", "USB", "CW", "CW-R", "AM", "FM", "RTTY", "RTTY-R", "LSB-D", "USB-D", "FM-D"};
        mem_lo = 1; mem_hi = 99;
        has_tune = true;
    } else if (k == "yaesu5") {
        add(YAESU5);
        modes = {"LSB", "USB", "CW", "CW-R", "AM", "FM", "DIG", "PKT"};
    } else if (k == "rigctld") {
        add(RIGCTLD);
        modes = {"LSB", "USB", "CW", "CWR", "AM", "FM", "RTTY", "RTTYR", "PKTLSB", "PKTUSB", "PKTFM"};
        has_cw = has_tune = true;
    } else if (k == "flrig") {
        add(FLRIG);
        has_tune = true;   // its own mode names are asked for when the window opens
    }
    for (auto& it : items) if (it.scale == "W" && it.hi > max_power) it.hi = max_power;
    limit();
}

// ---------------------------------------------------------------- reading and writing
static int be(const Str& d, size_t at, int n) { return (int)bcd_to_int((const uint8_t*)d.data() + at, n, false); }
static Str bcd(int v, int n, bool le = false) { auto b = int_to_bcd(v, n, le); return Str(b.begin(), b.end()); }
static bool decode_icom(const RigItem& it, const Str& d, RigValue& v) {
    const Str& e = it.enc;
    size_t n = d.size();
    auto digits = [&]() { for (unsigned char c : d) if ((c >> 4) > 9 || (c & 15) > 9) return false; return true; };
    if (e == "text") { v.text = u::trim(Str(d.c_str(), strnlen(d.data(), n))); return true; }
    if (!n || (!digits() && e != "ip")) return false;
    v.width = (int)n;
    if (e == "u1") { if (n != 1) return false; v.n = be(d, 0, 1); return true; }
    if (e == "u2") { if (n != 2) return false; v.n = be(d, 0, 2); return true; }
    if (e == "port") { if (n != 3) return false; v.n = be(d, 0, 3); return true; }
    if (e == "ant") { if (n > 2) return false; v.n = be(d, 0, 1); v.tail = d.substr(1); return true; }
    if (e == "rit") { if (n != 3) return false; v.n = (int)bcd_to_int((const uint8_t*)d.data(), 2) * (d[2] ? -1 : 1); return true; }
    if (e == "ref") { if (n != 3) return false; v.n = be(d, 0, 2) / 50 * (d[2] ? -1 : 1); return true; }   // in half dB
    if (e == "span") { if (n != 5) return false; v.n = (int)bcd_to_int((const uint8_t*)d.data(), 5); return true; }
    if (e == "tone") { if (n != 2 && n != 3) return false; v.n = be(d, n - 2, 2); return true; }
    if (e == "hl") {
        if (n != 2) return false;
        int h = be(d, 0, 1), l = be(d, 1, 1);
        v.text = (h ? std::to_string(h * 100) : Str("through")) + " - " + (l < 25 ? std::to_string(l * 100) : Str("through"));
        return true;
    }
    if (e == "date") { if (n != 4) return false; v.text = u::fmt("%04d-%02d-%02d", be(d, 0, 2), be(d, 2, 1), be(d, 3, 1)); return true; }
    if (e == "time") { if (n != 2) return false; v.text = u::fmt("%02d:%02d", be(d, 0, 1), be(d, 1, 1)); return true; }
    if (e == "utc") { if (n != 3) return false; v.text = u::fmt("%c%02d:%02d", d[2] ? '-' : '+', be(d, 0, 1), be(d, 1, 1)); return true; }
    if (e == "off4") { if (n != 4) return false; v.text = u::fmt("%c%.3f", d[3] ? '-' : '+', bcd_to_int((const uint8_t*)d.data(), 3) / 10000.0); return true; }
    if (e == "edge") {
        if (n != 6) return false;
        v.text = u::fmt("%.3f - %.3f", bcd_to_int((const uint8_t*)d.data(), 3) / 10000.0, bcd_to_int((const uint8_t*)d.data() + 3, 3) / 10000.0);
        return true;
    }
    if (e == "rgb") { if (n != 6) return false; v.text = u::fmt("%d, %d, %d", be(d, 0, 2), be(d, 2, 2), be(d, 4, 2)); return true; }
    if (e == "ip") {
        if ((unsigned char)d[0] == 0xFF) { v.text = "(none)"; return true; }
        if (n != 8 || !digits()) return false;
        v.text = u::fmt("%d.%d.%d.%d", be(d, 0, 2), be(d, 2, 2), be(d, 4, 2), be(d, 6, 2));
        return true;
    }
    return false;
}
static CatError want(const Str& s) { return CatError("Write it like this: " + s); }
static Str encode_icom(const RigItem& it, const RigValue& v) {
    const Str& e = it.enc;
    if (e == "u1") return bcd(v.n, 1);
    if (e == "u2") return bcd(v.n, 2);
    if (e == "port") return bcd(v.n, 3);
    if (e == "ant") return bcd(v.n, 1) + v.tail;
    if (e == "rit") return bcd(std::abs(v.n), 2, true) + (char)(v.n < 0);
    if (e == "ref") return bcd(std::abs(v.n) * 50, 2) + (char)(v.n < 0);
    if (e == "span") return bcd(v.n, 5, true);
    if (e == "tone") return Str(v.width == 2 ? 0 : 1, '\0') + bcd(v.n, 2);
    if (e == "text") return v.text;
    int a = 0, b = 0, c = 0;
    if (e == "hl") {
        auto p = u::split(u::lower(v.text), '-');
        if (p.size() != 2) throw want("100 - 2400, or through - through");
        auto num = [&](const Str& s, int thr, int lo, int hi) {
            Str t = u::trim(s);
            if (t == "through") return thr;
            int x = (int)u::to_int(t).value_or(-1);
            if (x % 100 || x < lo || x > hi) throw want("100 - 2400, or through - through (in steps of 100 Hz)");
            return x / 100;
        };
        a = num(p[0], 0, 100, 2000); b = num(p[1], 25, 500, 2400);
        if (a >= b) throw CatError("The first frequency must be the lower one");
        return bcd(a, 1) + bcd(b, 1);
    }
    if (e == "date") {
        if (sscanf(v.text.c_str(), "%d-%d-%d", &a, &b, &c) != 3 || a < 2020 || a > 2099 || b < 1 || b > 12 || c < 1 || c > 31) throw want("2026-12-25");
        return bcd(a, 2) + bcd(b, 1) + bcd(c, 1);
    }
    if (e == "time") {
        if (sscanf(v.text.c_str(), "%d:%d", &a, &b) != 2 || a < 0 || a > 23 || b < 0 || b > 59) throw want("18:05");
        return bcd(a, 1) + bcd(b, 1);
    }
    if (e == "utc") {
        char s = 0;
        if (sscanf(v.text.c_str(), "%c%d:%d", &s, &a, &b) != 3 || (s != '+' && s != '-') || a < 0 || a > 14 || b < 0 || b > 59 || a * 60 + b > 840) throw want("-05:00");
        return bcd(a, 1) + bcd(b, 1) + (char)(s == '-');
    }
    if (e == "off4") {
        auto x = u::to_double(v.text);
        if (!x || std::fabs(*x) >= 10) throw want("-0.100 (MHz)");
        return bcd((int)std::lround(std::fabs(*x) * 1000) * 10, 3, true) + (char)(*x < 0);
    }
    if (e == "edge") {
        double p = 0, q = 0;
        if (sscanf(v.text.c_str(), "%lf - %lf", &p, &q) != 2 || p <= 0 || q <= p || q > 99) throw want("14.000 - 14.350 (MHz)");
        return bcd((int)std::lround(p * 1000) * 10, 3, true) + bcd((int)std::lround(q * 1000) * 10, 3, true);
    }
    if (e == "rgb") {
        if (sscanf(v.text.c_str(), "%d , %d , %d", &a, &b, &c) != 3 || std::min({a, b, c}) < 0 || std::max({a, b, c}) > 255) throw want("255, 128, 0 (red, green, blue)");
        return bcd(a, 2) + bcd(b, 2) + bcd(c, 2);
    }
    throw CatError("this is not changed from here");
}
std::optional<RigValue> RigCommands::read(Rig& r, const RigItem& it) const {
    RigValue v;
    if (kind == "icom") {
        Str q = bytes(it.get), a;
        try { a = r.raw(q); } catch (CatError& e) { if (u::contains(e.what(), "NG")) return std::nullopt; throw; }
        if (a.empty()) throw CatError("No answer from the radio");
        if (a.size() < q.size() || a.compare(0, q.size(), q) != 0) return std::nullopt;
        if (!decode_icom(it, a.substr(q.size()), v)) return std::nullopt;
        return v;
    }
    if (kind == "kenwood" || kind == "yaesu") {
        Str a;
        try { a = r.raw(it.get + ";"); } catch (CatError& e) { if (u::contains(e.what(), "refused")) return std::nullopt; throw; }
        if (a.empty()) throw CatError("No answer from the radio");
        if (!u::starts(a, it.get)) return std::nullopt;
        Str d = a.substr(it.get.size(), a.size() - it.get.size() - 1);
        if (it.enc == "sg") {   // a sign and four digits, on some radios with a digit before them
            size_t p = d.find_first_of("+-");
            if (p == Str::npos || d.size() < p + 5) return std::nullopt;
            v.tail = d.substr(0, p);
            v.n = (int)u::to_int(d.substr(p + 1, 4)).value_or(0) * (d[p] == '-' ? -1 : 1);
            return v;
        }
        if (d.empty()) return std::nullopt;
        int w = it.width ? std::min<int>(it.width, (int)d.size()) : (int)d.size();
        Str num = u::trim(d.substr(0, w));
        if (!u::is_digits(num) || num.size() > 6) return std::nullopt;
        v.n = std::stoi(num); v.width = w; v.tail = d.substr(w);
        return v;
    }
    if (kind == "yaesu5") {
        Str a = r.raw(Str("\0\0\0\0\xE7", 5));
        if (a.empty()) throw CatError("No answer from the radio");
        v.n = a[0] & 15;
        return v;
    }
    Str a;   // rigctld and flrig
    try { a = u::trim(r.raw(it.get)); }
    catch (CatError& e) { if (u::contains(e.what(), "refused") || u::contains(e.what(), "fault")) return std::nullopt; throw; }
    auto x = u::to_double(a);
    if (!x) return std::nullopt;
    v.n = (int)std::lround(*x * (it.enc == "f" ? 100 : it.enc == "w1" ? 10 : 1));
    return v;
}
void RigCommands::write(Rig& r, const RigItem& it, const RigValue& v, const std::optional<RigValue>& was) const {
    if (it.flags & (RigItem::RO | RigItem::LOCK)) throw CatError("this is not changed from here");
    if (!it.is_text() && it.choices.empty() && (v.n < it.lo || v.n > it.hi)) throw CatError(u::fmt("it goes from %d to %d", it.lo, it.hi));
    if (kind == "icom") {
        RigValue x = v;
        if (was) { x.tail = was->tail; x.width = was->width; }
        if (r.raw(bytes(it.get) + encode_icom(it, x)).empty()) throw CatError("No answer from the radio");
        return;
    }
    if (kind == "kenwood" || kind == "yaesu") {
        if (!was) throw CatError("the radio has not told its value yet");
        Str s = it.get;
        if (it.enc == "sg") s += was->tail + u::fmt("%c%04d", v.n < 0 ? '-' : '+', std::abs(v.n));
        else s += u::fmt("%0*d", was->width, v.n) + (it.flags & RigItem::KEEP ? was->tail : Str());
        r.raw(s + ";", false);
        return;
    }
    if (kind == "rigctld") {
        Str c = it.get;
        c[0] = (char)toupper((unsigned char)c[0]);
        r.raw(c + " " + (it.enc == "f" ? u::fmt("%.2f", v.n / 100.0) : std::to_string(v.n)));
        return;
    }
    if (kind == "flrig") {
        r.raw(u::replace_all(it.get, ".get_", ".set_") + "|" + (it.name == "RF gain" ? "double|" : "int|") + std::to_string(v.n));
        return;
    }
    throw CatError("this is not changed from here");
}
static double curve(double v, std::initializer_list<std::pair<double, double>> t) {
    const std::pair<double, double>* p = nullptr;
    for (auto& q : t) {
        if (p && v <= q.first) return p->second + (q.second - p->second) * (v - p->first) / (q.first - p->first);
        p = &q;
    }
    return p ? p->second : v;
}
Str RigCommands::show(const RigItem& it, const RigValue& v, const Str& mode) const {
    if (it.is_text()) return v.text;
    for (auto& c : it.choices) if (c.first == v.n) return c.second;
    const Str& s = it.scale;
    int n = v.n, span = std::max(1, it.hi - it.lo);
    if (!it.choices.empty()) return "value " + std::to_string(n);
    if (s == "pct") return u::fmt("%d%%", (int)std::lround((n - it.lo) * 100.0 / span));
    if (s == "pct1") return std::to_string((int)std::lround(1 + n * 99 / 255.0));
    if (s == "watts") return u::fmt("%d W", (int)std::lround(n / 255.0 * max_power));
    if (s == "frwatts") return u::fmt("%d W", (int)std::lround(n / 100.0 * max_power));
    if (s == "mid") return u::fmt("%+d", (int)std::lround((n - 128) * 100 / (n < 128 ? 128.0 : 127.0)));
    if (s == "apf") return u::fmt("%+d Hz", (int)std::lround((n - 128) * 55 / (n < 128 ? 128.0 : 127.0)) * 10);
    if (s == "pitch") return u::fmt("%d Hz", (int)std::lround((300 + n * 600 / 255.0) / 5) * 5);
    if (s == "wpm") return u::fmt("%d WPM", (int)std::lround(6 + n * 42 / 255.0));
    if (s == "dots") return u::fmt("%.1f dots", 2 + n * 11 / 255.0);
    if (s == "ten") return u::fmt("%d", (int)std::lround(n / 25.5));
    if (s == "plus1") return std::to_string(n + 1);
    if (s == "tone5") return u::fmt("%+d", n - 5);
    if (s == "tenth") return u::fmt("%.1f s", n / 10.0);
    if (s == "ratio") return u::fmt("1:1:%.1f", n / 10.0);
    if (s == "sec") return u::fmt("%d s", n);
    if (s == "db" || s == "dB") return u::fmt("%d dB", n);
    if (s == "halfdb") return u::fmt("%+.1f dB", n / 2.0);
    if (s == "hz") return u::fmt("%d Hz", n);
    if (s == "hz10") return u::fmt("%d Hz", n * 10);
    if (s == "kp") return u::fmt("%d Hz", 300 + n * 10);
    if (s == "ms") return u::fmt("%d ms", n);
    if (s == "W") return u::fmt("%d W", n);
    if (s == "WPM") return u::fmt("%d WPM", n);
    if (s == "fw") {
        bool am = u::starts(mode, "AM");
        return u::fmt("%d Hz", am ? 200 + n * 200 : n < 10 ? 50 + n * 50 : 600 + (n - 10) * 100);
    }
    if (s == "agct") {
        static const char* A[] = {"Off", "0.1 s", "0.2 s", "0.3 s", "0.5 s", "0.8 s", "1.2 s", "1.6 s", "2.0 s", "2.5 s", "3.0 s", "4.0 s", "5.0 s", "6.0 s"};
        static const char* B[] = {"Off", "0.3 s", "0.5 s", "0.8 s", "1.2 s", "1.6 s", "2.0 s", "2.5 s", "3.0 s", "4.0 s", "5.0 s", "6.0 s", "7.0 s", "8.0 s"};
        return n >= 0 && n < 14 ? (u::starts(mode, "AM") ? B : A)[n] : std::to_string(n);
    }
    if (s == "smeter") return n <= 120 ? u::fmt("S%d", (int)std::lround(n / 120.0 * 9)) : u::fmt("S9+%d", (int)std::lround((n - 120) / 121.0 * 60));
    if (s == "db9") return n <= 0 ? u::fmt("S%d", std::max(0, 9 + (int)std::lround(n / 6.0))) : u::fmt("S9+%d", n);
    if (s == "po") return u::fmt("%.0f W", curve(n, {{0, 0}, {143, .5}, {213, 1}, {255, 1.2}}) * max_power);
    if (s == "swr") return n >= 255 ? ">6" : u::fmt("%.1f", curve(n, {{0, 1}, {48, 1.5}, {80, 2}, {120, 3}, {255, 6}}));
    if (s == "swr10") return u::fmt("%.1f", n / 10.0);
    if (s == "alc") return u::fmt("%d%%", (int)std::lround(n / 1.2));
    if (s == "comp") return u::fmt("%.0f dB", curve(n, {{0, 0}, {130, 15}, {210, 30}, {255, 38}}));
    if (s == "vd") return u::fmt("%.1f V", curve(n, {{0, 0}, {13, 10}, {241, 16}, {255, 16.4}}));
    if (s == "id") return u::fmt("%.1f A", curve(n, {{0, 0}, {97, 10}, {146, 15}, {241, 25}, {255, 26.5}}));
    if (s == "bar") return u::fmt("%d%%", (int)std::lround((n - it.lo) * 100.0 / span));
    return std::to_string(n);
}
Str RigCommands::hint(const RigItem& it) const {
    if (it.enc == "hl") return "100 - 2400 (Hz), \"through\" for none";
    if (it.enc == "date") return "year-month-day";
    if (it.enc == "time") return "hours:minutes";
    if (it.enc == "utc") return "-05:00";
    if (it.enc == "off4") return "MHz, with + or -";
    if (it.enc == "edge") return "MHz, low - high";
    if (it.enc == "rgb") return "red, green, blue: 0 to 255 each";
    if (it.enc == "text") return u::fmt("%d to %d characters", it.lo, it.hi);
    return "";
}
RigValue RigCommands::parse(const RigItem& it, const Str& typed) const {
    RigValue v;
    v.text = u::trim(typed);
    if (it.enc == "text") {
        if ((int)v.text.size() < it.lo || (int)v.text.size() > it.hi) throw CatError(hint(it));
        for (unsigned char c : v.text) if (c < 32 || c > 126) throw CatError("Only plain letters, digits and signs");
        return v;
    }
    if (it.is_text()) { encode_icom(it, v); return v; }
    auto n = u::to_int(v.text);
    if (!n || *n < it.lo || *n > it.hi) throw CatError(u::fmt("A number from %d to %d", it.lo, it.hi));
    v.n = (int)*n;
    return v;
}

// ---------------------------------------------------------------- doing things
void RigCommands::ptt(Rig& r, bool on) const {
    if (kind == "icom") { if (r.raw(Str(on ? "\x1C\0\x01" : "\x1C\0\0", 3)).empty()) throw CatError("No answer from the radio"); }
    else if (kind == "kenwood") r.raw(on ? "TX;" : "RX;", false);
    else if (kind == "yaesu") r.raw(on ? "TX1;" : "TX0;", false);
    else if (kind == "yaesu5") r.raw(Str("\0\0\0\0", 4) + (char)(on ? 0x08 : 0x88));
    else if (kind == "rigctld") r.raw(on ? "T 1" : "T 0");
    else r.raw(Str("rig.set_ptt|int|") + (on ? "1" : "0"));
}
static IcomRig* g90(Rig& r) { auto* i = dynamic_cast<IcomRig*>(&r); return i && i->g90 ? i : nullptr; }
static Str bare(const Str& mode) { return u::ends(mode, "-D") ? mode.substr(0, mode.size() - 2) : mode; }
bool RigCommands::voice_mode(const Str& mode) const {
    static const std::set<Str> V = {"LSB", "USB", "SSB", "AM", "FM", "FMN", "FM-N", "NFM", "PKTLSB", "PKTUSB", "PKTFM", "DIG", "PKT"};
    Str b = bare(u::upper(mode));
    return V.count(b) || (kind == "flrig" && (u::contains(b, "SB") || u::contains(b, "DATA") || u::contains(b, "DIG") || u::contains(b, "PKT") || u::contains(b, "FM")));
}
bool RigCommands::needs_data(const Str& mode) const {
    static const std::set<Str> V = {"LSB", "USB", "AM", "FM"};
    if (!V.count(mode)) return false;   // it is one already
    if (kind == "kenwood") return !u::contains(model, "Elecraft");
    if (kind == "yaesu" || kind == "rigctld") return mode != "AM";
    if (u::contains(model, "G90")) return u::ends(mode, "SB");   // L-D and U-D
    return kind == "icom" || (kind == "flrig" && u::ends(mode, "SB"));
}
void RigCommands::computer_sound(Rig& r, const Str& mode, int filter, bool on) const {
    if (kind == "kenwood") { try { r.raw(on ? "DA1;" : "DA0;", false); } catch (CatError&) { if (!on) throw; } return; }
    if (!on) { set_mode(r, mode, filter); return; }
    try {
        if (kind == "rigctld") set_mode(r, "PKT" + mode, 0);
        else if (kind == "flrig") {   // each radio has its own names there
            const char x = mode[0];
            for (auto& m : u::split(r.raw("rig.get_modes"), ',', true)) {
                Str n = u::upper(u::trim(m));
                static const std::vector<Str> U = {"USB-D", "USB-D1", "DATA-U", "DATA-USB", "PKT-U", "PKTUSB", "PSK-U", "DIGU", "D-USB", "USB-DATA"}, L = {"LSB-D", "LSB-D1", "DATA-L", "DATA-LSB", "PKT-L", "PKTLSB", "PSK-L", "DIGL", "D-LSB", "LSB-DATA"};
                auto& v = x == 'U' ? U : L;
                if (std::find(v.begin(), v.end(), n) != v.end()) { set_mode(r, u::trim(m), 0); return; }
            }
        } else {
            set_mode(r, mode + "-D", filter);
            if (g90(r)) std::this_thread::sleep_for(std::chrono::milliseconds(150));   // its sound input changes over too
        }
    } catch (ModeError&) { throw; }   // it would send the hand microphone
    catch (CatError& e) {
        if (!u::contains(e.what(), "NG") && !u::contains(e.what(), "refused") && !u::contains(e.what(), "has no mode")) throw;   // an older radio without data modes: as it is
    }
}
static const RigItem* input_item(const std::vector<RigItem>& items, bool data) {
    for (auto& it : items)
        if (data ? it.name == "Input with data mode on" || it.name == "Input with data mode 1" : it.name == "Input with data mode off") return &it;
    return nullptr;
}
Str RigCommands::sound_item(bool data) const { auto* it = input_item(items, data); return it ? it->name : ""; }
Str RigCommands::sound_input(Rig& r, bool data) const {
    auto* it = input_item(items, data);
    if (!it) return "";
    try {
        auto v = read(r, *it);
        int same = 0;
        Str t;
        if (v) for (auto& c : it->choices) if (c.first == v->n) { same++; t = c.second; }
        return same == 1 ? t : "";
    } catch (CatError&) { return ""; }
}
void RigCommands::send_sound(Rig& r, bool on) const {
    if (on && kind == "kenwood" && (u::contains(model, "590") || u::contains(model, "890") || u::contains(model, "990") || u::contains(model, "480"))) r.raw("TX1;", false);   // TX; would send the microphone
    else ptt(r, on);
}
void RigCommands::tune(Rig& r) const {
    if (kind == "icom") r.raw(Str("\x1C\x01\x02", 3));
    else if (kind == "kenwood") r.raw("AC111;", false);
    else if (kind == "yaesu") r.raw("AC002;", false);
    else if (kind == "rigctld") r.raw("G TUNE");
    else r.raw("rig.tune");
}
void RigCommands::send_cw(Rig& r, const Str& text0) const {
    Str text = u::upper(text0);
    if (kind == "icom") {
        if (text.empty()) { r.raw("\x17\xFF"); return; }
        for (size_t i = 0; i < text.size(); i += 30) r.raw("\x17" + text.substr(i, 30));
    } else if (kind == "kenwood") {
        if (text.empty()) { r.raw("KY0;", false); return; }
        for (size_t i = 0; i < text.size(); i += 24) {
            Str t = text.substr(i, 24);
            for (int k = 0; k < 100 && r.raw("KY;") == "KY1;"; k++) r.pump(100);   // its buffer is full
            r.raw("KY " + t + (u::contains(model, "Elecraft") ? Str() : Str(24 - t.size(), ' ')) + ";", false);   // an Elecraft would send the spaces
        }
    } else if (kind == "rigctld") r.raw(text.empty() ? "\\stop_morse" : "b " + text);
}
void RigCommands::power_off(Rig& r) const {
    if (kind == "icom") r.raw(Str("\x18\0", 2));
    else if (kind == "kenwood" || kind == "yaesu") r.raw("PS0;", false);
    else throw CatError("this connection cannot turn the radio off");
}
bool RigCommands::has_vfo(const Str& w) const {
    if (kind == "flrig" || kind == "rigctld") return w == "A" || w == "B";
    if (kind == "yaesu5") return w == "A/B";
    if (kind == "kenwood") return w == "A" || w == "B" || (w == "A=B" && !u::contains(model, "Elecraft"));
    if (kind == "yaesu") return w == "A=B" || w == "A/B";
    return true;
}
void RigCommands::vfo(Rig& r, const Str& w) const {
    if (kind == "icom") r.raw(w == "A" ? Str("\x07\0", 2) : w == "B" ? Str("\x07\x01") : w == "A=B" ? Str("\x07\xA0") : Str("\x07\xB0"));
    else if (kind == "kenwood") { if (w == "A=B") r.raw("VV;", false); else { r.raw(w == "A" ? "FR0;" : "FR1;", false); r.raw(w == "A" ? "FT0;" : "FT1;", false); } }
    else if (kind == "yaesu") r.raw(w == "A=B" ? "AB;" : "SV;", false);
    else if (kind == "yaesu5") r.raw(Str("\0\0\0\0\x81", 5), false);
    else if (kind == "rigctld") r.raw(w == "A" ? "V VFOA" : "V VFOB");
    else r.raw("rig.set_AB|string|" + w);
}
double RigCommands::other_vfo(Rig& r) const {
    try {
        if (kind == "icom") {
            Str a = r.raw("\x25\x01");
            if (a.size() >= 7) return bcd_to_int((const uint8_t*)a.data() + 2, 5) / 1e6;
        } else if (kind == "kenwood" || kind == "yaesu") {
            Str a = r.raw("FB;");
            if (a.size() > 6) return u::to_double(a.substr(2, a.size() - 3)).value_or(0) / 1e6;
        } else if (kind == "flrig") return u::to_double(r.raw("rig.get_vfoB")).value_or(0) / 1e6;
    } catch (CatError&) {}
    return 0;
}
static const std::vector<std::tuple<Str, double, Str, int, int>> BANDS_AT = {   // band, a place to start, its mode, Icom's register, Yaesu's
    {"160m", 1.900, "LSB", 1, 0}, {"80m", 3.800, "LSB", 2, 1}, {"60m", 5.3305, "USB", 0, 2}, {"40m", 7.200, "LSB", 3, 3}, {"30m", 10.110, "CW", 4, 4}, {"20m", 14.200, "USB", 5, 5},
    {"17m", 18.130, "USB", 6, 6}, {"15m", 21.300, "USB", 7, 7}, {"12m", 24.950, "USB", 8, 8}, {"10m", 28.400, "USB", 9, 9}, {"6m", 50.125, "USB", 10, 10},
    {"2m", 144.200, "USB", 0, -1}, {"70cm", 432.100, "USB", 0, -1}, {"23cm", 1296.100, "USB", 0, -1},
    {"13cm", 2304.100, "USB", 0, -1}, {"6cm", 5760.100, "USB", 0, -1}};
void RigCommands::band(Rig& r, const Str& b) const {
    for (auto& [name, mhz, mode, reg, yreg] : BANDS_AT) {
        if (name != b) continue;
        if (kind == "yaesu" && yreg >= 0 && !u::contains(model, "FT-450")) { r.raw(u::fmt("BS%02d;", yreg), false); return; }
        if (kind == "icom" && reg && !memfmt_.empty()) {   // the first of the radio's own registers for the band
            try {
                Str a = r.raw(Str("\x1A\x01", 2) + bcd(reg, 1) + "\x01");
                if (a.size() >= 11) {
                    double f = bcd_to_int((const uint8_t*)a.data() + 4, 5) / 1e6;
                    if (freq_to_band(f) == b) {
                        r.set_freq(f);
                        r.raw(Str("\x06") + a.substr(9, 2));
                        bool data = a.size() > 11 && ((unsigned char)a[11] >> 4) == 1;
                        try { r.raw(Str("\x1A\x06", 2) + (char)(data ? 1 : 0) + (data ? a[10] : '\0')); } catch (CatError&) {}
                        return;
                    }
                }
            } catch (CatError&) {}
        }
        r.set_freq(mhz);
        set_mode(r, mode, 0);
        return;
    }
}
static const std::vector<std::pair<Str, int>> ICM = {{"LSB", 0}, {"USB", 1}, {"AM", 2}, {"CW", 3}, {"RTTY", 4}, {"FM", 5}, {"WFM", 6}, {"CW-R", 7}, {"RTTY-R", 8}, {"S-AM", 0x11}, {"PSK", 0x12}, {"PSK-R", 0x13},
    {"P25", 0x16}, {"DV", 0x17}, {"dPMR", 0x18}, {"NXDN-VN", 0x19}, {"NXDN-N", 0x20}, {"DCR", 0x21}, {"DD", 0x22}};
void RigCommands::set_mode(Rig& r, const Str& m0, int filter) const {
    Str m = m0;
    if (kind == "icom") {
        bool data = u::ends(m, "-D");
        if (data) m = m.substr(0, m.size() - 2);
        for (auto& [n, c] : ICM) if (n == m) {
            if (auto* x = g90(r)) { x->g90_mode(c, data, filter); return; }
            Str p = "\x06"; p += (char)c;
            if (filter) p += (char)filter;
            r.raw(p);
            if (m == "LSB" || m == "USB" || m == "AM" || m == "FM") {
                try { r.raw(Str("\x1A\x06", 2) + (char)(data ? 1 : 0) + (char)(data ? (filter ? filter : 1) : 0)); }
                catch (CatError&) { if (data) throw; }   // older radios have no data mode
            }
            return;
        }
    } else if (kind == "kenwood") {
        static const std::map<Str, Str> K = {{"LSB", "1"}, {"USB", "2"}, {"CW", "3"}, {"FM", "4"}, {"AM", "5"}, {"RTTY", "6"}, {"CW-R", "7"}, {"RTTY-R", "9"}};
        if (K.count(m)) { r.raw("MD" + K.at(m) + ";", false); return; }
    } else if (kind == "yaesu") {
        static const std::map<Str, Str> Y = {{"LSB", "1"}, {"USB", "2"}, {"CW", "3"}, {"FM", "4"}, {"AM", "5"}, {"RTTY", "6"}, {"CW-R", "7"}, {"LSB-D", "8"}, {"RTTY-R", "9"}, {"FM-D", "A"}, {"USB-D", "C"}, {"PSK", "E"}, {"C4FM", "E"}};
        if (Y.count(m)) { r.raw("MD0" + Y.at(m) + ";", false); return; }
    } else if (kind == "yaesu5") {
        static const std::map<Str, int> Y = {{"LSB", 0}, {"USB", 1}, {"CW", 2}, {"CW-R", 3}, {"AM", 4}, {"FM", 8}, {"DIG", 10}, {"PKT", 12}};
        if (Y.count(m)) { r.raw(Str(1, (char)Y.at(m)) + Str("\0\0\0\x07", 4), false); return; }
    } else if (kind == "rigctld") { r.raw("M " + m + " 0"); return; }
    else { r.raw("rig.set_mode|string|" + m); return; }
    throw CatError("this radio has no mode " + m0);
}
std::pair<Str, int> RigCommands::get_mode(Rig& r) const {
    if (auto* x = g90(r)) {
        auto g = x->g90_mode();
        if (!g) throw CatError("No answer from the radio");
        Str m = u::fmt("0x%02X", g->mode);
        for (auto& [n, c] : ICM) if (c == g->mode) m = n;
        return {m + (g->data ? "-D" : ""), g->filter};
    }
    if (kind == "icom") {
        Str a = r.raw("\x04");
        if (a.size() < 2) throw CatError("No answer from the radio");
        Str m = u::fmt("0x%02X", (unsigned char)a[1]);
        for (auto& [n, c] : ICM) if (c == (unsigned char)a[1]) m = n;
        int f = a.size() > 2 ? a[2] : 0;
        if (m == "LSB" || m == "USB" || m == "AM" || m == "FM") {
            try { Str d = r.raw(Str("\x1A\x06", 2)); if (d.size() >= 3 && d[2]) m += "-D"; } catch (CatError&) {}
        }
        return {m, f};
    }
    Str m = r.read().mode;
    if (kind == "yaesu" && m == "C4FM" && std::find(modes.begin(), modes.end(), "PSK") != modes.end()) m = "PSK";   // the same letter, by radio
    return {m, 0};
}

// ---------------------------------------------------------------- memories
struct Field { char c; size_t at, len; };
static std::vector<Field> fields(const Str& fmt) {   // "%4.5f": 5 bytes from the 4th on hold f. Counted from the first byte after 1A 00
    std::vector<Field> out;
    for (auto& p : u::split_ws(fmt)) {
        int a = 0, n = 0; char c = 0;
        if (sscanf(p.c_str(), "%%%d.%d%c", &a, &n, &c) == 3) out.push_back({c, (size_t)a - 1, (size_t)n});
    }
    return out;
}
Str RigCommands::memory_name(int ch) const {
    if (kind == "icom" && mem_hi == 101 && ch >= 100) return ch == 100 ? "P1" : "P2";
    return std::to_string(ch);
}
static Str mem_address(const std::vector<Field>& fs, int group, int ch) {
    Str s;
    for (auto& f : fs) { if (f.c == 'a') s += bcd(group, (int)f.len); if (f.c == 'b') s += bcd(ch, (int)f.len); }
    return s;
}
RigMemory RigCommands::memory_from(int ch, const Str& d) const {
    RigMemory m;
    m.ch = ch;
    m.raw = d;
    for (auto& f : fields(memfmt_)) {
        if (f.at >= d.size()) continue;
        Str x = d.substr(f.at, f.len);
        unsigned char b = x[0];
        if (f.c == 'f') m.mhz = bcd_to_int((const uint8_t*)x.data(), x.size()) / 1e6;
        else if (f.c == 'g') { m.mode = u::fmt("0x%02X", b); for (auto& [n, c] : ICM) if (c == b) m.mode = n; }
        else if (f.c == 'h') m.filter = "FIL" + std::to_string(b);
        else if (f.c == 'k') m.data = (b >> 4) != 0;
        else if (f.c == 'i') m.data = b != 0;
        else if (f.c == 'd') m.split = (b >> 4) == 1;
        else if (f.c == 'z') m.name = u::trim(d.substr(f.at));
    }
    m.empty = m.mhz <= 0;
    return m;
}
std::optional<RigMemory> RigCommands::read_memory(Rig& r, int group, int ch) const {
    RigMemory m;
    m.ch = ch;
    if (kind == "icom") {
        auto fs = fields(memfmt_);
        Str adr = mem_address(fs, group, ch), a;
        try { a = r.raw(Str("\x1A\0", 2) + adr); } catch (CatError& e) { if (u::contains(e.what(), "NG")) return std::nullopt; throw; }
        if (a.empty()) throw CatError("No answer from the radio");
        Str d = a.substr(2);
        if (d.size() <= adr.size() + 1) return m;   // FF: nothing in it
        return memory_from(ch, d);
    }
    Str q = kind == "yaesu" ? u::fmt("MR%03d;", ch) : u::contains(model, "890") ? u::fmt("MA0%03d;", ch) : u::fmt("MR0%03d;", ch), a;
    try { a = r.raw(q); } catch (CatError& e) { if (u::contains(e.what(), "refused")) return m; throw; }
    if (a.empty()) throw CatError("No answer from the radio");
    std::smatch s;
    if (kind == "yaesu") {
        static const std::regex Y(R"(^MR(\d{3})(\d{8,9})[+-]\d{4}\d\d(\w).*)");
        static const char* M[] = {"", "LSB", "USB", "CW", "FM", "AM", "RTTY", "CW-R", "LSB-D", "RTTY-R", "FM-D", "FM", "USB-D", "AM", "PSK", "FM-D"};
        if (!std::regex_match(a, s, Y)) return m;
        m.mhz = std::stod(s[2]) / 1e6;
        m.mode = M[strtol(s[3].str().c_str(), nullptr, 16) & 15];
        try {
            Str t = r.raw(u::fmt("MT%03d;", ch));
            if (t.size() >= 13 + 6) m.name = u::trim(t.substr(t.size() - 13, 12));
        } catch (CatError&) {}
    } else {
        static const std::regex K(R"(^M[RA]0([ \d]\d\d)(\d{11})(\d).*)");
        static const char* M[] = {"", "LSB", "USB", "CW", "FM", "AM", "RTTY", "CW-R", "", "RTTY-R"};
        if (!std::regex_match(a, s, K)) return m;
        m.mhz = std::stod(s[2]) / 1e6;
        m.mode = M[s[3].str()[0] - '0'];
        size_t at = u::contains(model, "890") ? 38 : 41;
        if (a.size() > at + 1) m.name = u::trim(a.substr(at, a.size() - at - 1));
    }
    m.empty = m.mhz <= 0;
    return m;
}
void RigCommands::write_memory(Rig& r, int group, const RigMemory& m, const RigMemory& was) const {
    if (!mem_write) throw CatError("memories of this radio are only read from here");
    auto fs = fields(memfmt_);
    size_t end = 0;
    for (auto& f : fs) {
        end = std::max(end, f.at + f.len);
        if (was.raw.empty() && strchr("wxy+DZ", f.c)) throw CatError("an empty channel of this radio is filled on the radio");
    }
    Str d = was.raw;
    if (d.empty()) {
        d = Str(end, '\0');
        for (auto& f : fs) {
            Str x;
            switch (f.c) {
                case 'n': case 'N': case 'o': case 'O': x = Str("\0\x08\x85", 3); break;     // 88.5 Hz
                case 'q': case 'Q': x = Str("\0\x23", 2); break;
                case 't': case 'T': case 'u': case 'U': case 'v': case 'V': case 'z': x = Str(f.len, ' '); break;
                default: continue;
            }
            d.replace(f.at, f.len, x);
        }
    }
    d.replace(0, mem_address(fs, group, m.ch).size(), mem_address(fs, group, m.ch));
    int code = -1;
    for (auto& [n, c] : ICM) if (n == m.mode) code = c;
    if (code < 0) throw CatError("the mode " + m.mode + " is not known");
    int fil = m.filter.empty() ? 1 : m.filter.back() - '0';
    for (auto& f : fs) {
        if (f.at + f.len > d.size() && f.c != 'z') continue;
        unsigned char b = d.size() > f.at ? d[f.at] : 0;
        switch (f.c) {
            case 'f': case 'F': { auto x = int_to_bcd(std::llround(m.mhz * 1e6), (int)f.len); d.replace(f.at, f.len, Str(x.begin(), x.end())); break; }
            case 'g': case 'G': d[f.at] = (char)code; break;
            case 'h': case 'H': d[f.at] = (char)fil; break;
            case 'k': case 'K': d[f.at] = (char)((m.data ? 0x10 : 0) | (b & 15)); break;
            case 'i': case 'I': d[f.at] = (char)(m.data ? 1 : 0); break;
            case 'd': d[f.at] = (char)(b & 15); break;   // both halves are the same: no split
            case 'z': {
                size_t n = d.size() > f.at ? d.size() - f.at : f.len;
                Str x = m.name.substr(0, n);
                d.replace(f.at, Str::npos, x + Str(n - x.size(), ' '));
                break;
            }
        }
    }
    if (r.raw(Str("\x1A\0", 2) + d).empty()) throw CatError("No answer from the radio");
}
void RigCommands::restore_memory(Rig& r, int group, int ch, const Str& raw) const {
    if (!mem_write) throw CatError("memories of this radio are only read from here");
    auto fs = fields(memfmt_);
    Str adr = mem_address(fs, group, ch);
    size_t least = 0, end = 0;
    for (auto& f : fs) { end = std::max(end, f.at + f.len); if (f.c == 'f' || f.c == 'g') least = std::max(least, f.at + f.len); }
    if (raw.size() <= least || raw.size() > end + 16) throw CatError("the file holds something this radio cannot take");
    for (unsigned char c : raw) if (c >= 0xFB) throw CatError("the file holds something this radio cannot take");   // would end the command
    if (r.raw(Str("\x1A\0", 2) + adr + raw.substr(adr.size())).empty()) throw CatError("No answer from the radio");
}
void RigCommands::clear_memory(Rig& r, int group, int ch) const {
    if (!mem_write) throw CatError("memories of this radio are only read from here");
    if (memory_name(ch)[0] == 'P') throw CatError("the scan edges P1 and P2 cannot be cleared");
    if (r.raw(Str("\x1A\0", 2) + mem_address(fields(memfmt_), group, ch) + "\xFF").empty()) throw CatError("No answer from the radio");
}

// ---------------------------------------------------------------- typed commands
static Str icom_payload(const Str& b) {   // a whole frame may be typed as well
    if (b.size() > 5 && (unsigned char)b[0] == 0xFE && (unsigned char)b[1] == 0xFE) return b.substr(4, b.size() - 4 - ((unsigned char)b.back() == 0xFD ? 1 : 0));
    return b;
}
bool RigCommands::transmits(const Str& t0) const {
    Str t = u::upper(u::trim(t0));
    if (kind == "icom") {
        Str p = icom_payload(bytes(t));
        auto at = [&](size_t i) { return i < p.size() ? (unsigned char)p[i] : 0; };
        return (at(0) == 0x1C && p.size() > 2 && ((at(1) == 0 && at(2)) || (at(1) == 1 && at(2) == 2))) || (at(0) == 0x17 && at(1) != 0xFF) || (at(0) == 0x28 && at(2)) ||
               (at(0) == 0x29 && p.size() > 2 && transmits(rig_hex(p.substr(2))));
    }
    if (kind == "kenwood" || kind == "yaesu") {
        for (auto& c0 : u::split(t, ';', true)) {
            Str c = u::trim(c0), k = c.substr(0, 2);
            if (kind == "yaesu" ? (k == "TX" && c.size() > 2 && c[2] != '0') || (k == "MX" && c.size() > 2 && c[2] != '0') : k == "TX") return true;
            if (c.size() > 2 && c != "KY0" && (k == "KY" || k == "PB" || k == "LM" || k == "SW")) return true;
            if (k == "AC" && c.size() >= 5 && c[4] != '0' && !(kind == "yaesu" && c[4] == '1')) return true;
        }
        return false;
    }
    if (kind == "yaesu5") { Str p = bytes(t); return p.size() == 5 && (unsigned char)p[4] == 0x08; }
    if (kind == "rigctld") {
        auto w = u::split_ws(u::trim(t0));
        if (w.empty()) return false;
        if (w[0] == "T" || w[0] == "\\set_ptt") return w.size() > 1 && w.back() != "0";
        return w[0] == "b" || w[0] == "\\send_morse" || w[0] == "\\send_voice_mem" || w[0] == "w" || w[0] == "W" || w[0] == "\\send_cmd" ||
               ((w[0] == "G" || w[0] == "\\vfo_op") && u::contains(t, "TUNE")) || ((w[0] == "U" || w[0] == "\\set_func") && u::contains(t, "TUNER") && w.back() == "2");
    }
    Str l = u::lower(t);
    return u::contains(l, "ptt") || u::contains(l, "tune") || u::contains(l, "cwio") || u::contains(l, "fskio") || u::contains(l, "cat_") || u::contains(l, "rig.cmd") || !u::starts(l, "rig.");
}
Str RigCommands::typed(Rig& r, const Str& t0) const {
    Str t = u::trim(t0);
    if (t.empty()) return "";
    if (kind == "icom") {
        Str p = icom_payload(bytes(t));
        if (p.empty()) throw CatError("write the command in hex, such as 14 0A");
        Str a = r.raw(p);
        return a.empty() ? "(no answer)" : a == "\xFB" ? "OK (FB)" : rig_hex(a);
    }
    if (kind == "yaesu5") {
        Str p = bytes(t);
        unsigned char op = p.size() == 5 ? (unsigned char)p[4] : 0;
        if (op == 0xBC || op == 0xBE) throw CatError("this command writes to the radio's adjustment memory: it is not sent from here");
        Str a = r.raw(p);
        return a.empty() ? "(no answer)" : rig_hex(a);
    }
    if (kind == "kenwood" || kind == "yaesu") {
        Str out;
        for (auto& c : u::split(t, ';', true)) {
            Str a = r.raw(u::trim(c) + ";");
            out += (out.empty() ? "" : "  ") + (a.empty() ? "(no answer: normal for a setting)" : a);
        }
        return out;
    }
    if (kind == "flrig" && !u::starts(t, "rig.") && !u::starts(t, "main.")) return r.raw("rig.cat_string|string|" + t);
    if (kind == "flrig") {
        auto w = u::split_ws(t);
        if (w.size() == 1) return r.raw(w[0]);
        Str v = u::trim(t.substr(w[0].size()));
        return r.raw(w[0] + (u::contains(w[0], "freq") || u::contains(w[0], "vfo") || u::contains(w[0], "rfgain") ? "|double|" : u::to_int(v) ? "|int|" : "|string|") + v);
    }
    return r.raw(t);
}

double rig_mhz(const RigCommands& c, Rig& r) {
    if (c.kind == "icom") {
        Str a = r.raw("\x03");
        if (a.size() < 6) throw CatError("No answer from the radio");
        return bcd_to_int((const uint8_t*)a.data() + 1, a.size() - 1) / 1e6;
    }
    return r.read().mhz;
}
bool rig_sends(const RigCommands& c, Rig& r) {
    if (c.kind == "icom") { Str t = r.raw(Str("\x1C\0", 2)); return t.size() >= 3 && t[2]; }
    if (c.kind == "flrig") return u::trim(r.raw("rig.get_ptt")) == "1";
    if (c.kind == "rigctld") return u::trim(r.raw("t")) == "1";
    try {
        if (c.kind == "kenwood") { Str t = r.raw("IF;"); return t.size() > 30 && t[28] == '1'; }
        if (c.kind == "yaesu") { Str t = r.raw("TX;"); return t.size() >= 4 && t[2] != '0'; }
    } catch (CatError& e) { if (u::contains(e.what(), "refused")) return false; throw; }   // it cannot tell
    auto q = r.read();
    return q.meters.has_tx && q.meters.tx;
}
