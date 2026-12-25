// The IC-7300MK2's own menu as its CI-V reference guide (A7841-8EX) numbers it: section|name|number|kind|low|high|shown as|L = not changed from here
#include "rigctl.h"
const char* const IC7300MK2_MENU = R"X(
Tone, receive|SSB: audio range (Hz)|0001|hl
Tone, receive|SSB: bass|0002|u1|0|10|tone5
Tone, receive|SSB: treble|0003|u1|0|10|tone5
Tone, receive|AM: audio range (Hz)|0004|hl
Tone, receive|AM: bass|0005|u1|0|10|tone5
Tone, receive|AM: treble|0006|u1|0|10|tone5
Tone, receive|FM: audio range (Hz)|0007|hl
Tone, receive|FM: bass|0008|u1|0|10|tone5
Tone, receive|FM: treble|0009|u1|0|10|tone5
Tone, receive|CW: audio range (Hz)|0010|hl
Tone, receive|RTTY: audio range (Hz)|0011|hl
Tone, transmit|SSB: bass|0012|u1|0|10|tone5
Tone, transmit|SSB: treble|0013|u1|0|10|tone5
Tone, transmit|SSB: wide bandwidth|0014|tbw
Tone, transmit|SSB: middle bandwidth|0015|tbw
Tone, transmit|SSB: narrow bandwidth|0016|tbw
Tone, transmit|SSB data: bandwidth|0017|tbw
Tone, transmit|AM: bass|0018|u1|0|10|tone5
Tone, transmit|AM: treble|0019|u1|0|10|tone5
Tone, transmit|FM: bass|0020|u1|0|10|tone5
Tone, transmit|FM: treble|0021|u1|0|10|tone5
Function|Beep level|0022|u2|0|255|pct
Function|Beep level limit|0023|sw
Function|Confirmation beep|0024|sw
Function|Band edge beep|0025|u1|0|3|0=Off,1=On,2=On (own edges),3=On (own edges) and TX limit
Function|RF/SQL control|0026|u1|0|2|0=Auto,1=SQL,2=RF+SQL
Function|A knob cancels levels set by computer|0027|u1|0|1|0=All levels,1=Only the one turned
Function|MF band attenuator|0028|sw
Function|TX delay, HF|0029|u1|0|5|0=Off,1=10 ms,2=15 ms,3=20 ms,4=25 ms,5=30 ms
Function|TX delay, 50 MHz|0030|u1|0|5|0=Off,1=10 ms,2=15 ms,3=20 ms,4=25 ms,5=30 ms
Function|TX delay, 70 MHz|0031|u1|0|5|0=Off,1=10 ms,2=15 ms,3=20 ms,4=25 ms,5=30 ms
Function|Transmit time limit (computer or TRANSMIT key)|0032|u1|0|5|0=Off,1=3 min,2=5 min,3=10 min,4=20 min,5=30 min
Split|Quick split|0033|sw
Split|FM split offset, HF|0034|off4
Split|FM split offset, 50 MHz|0035|off4
Split|Split lock|0036|sw
Function|Tuner key|0037|u1|0|1|0=Manual,1=Auto
Function|Tune when transmitting starts|0038|sw
RTTY|Mark frequency|0039|u1|0|2|0=1275 Hz,1=1615 Hz,2=2125 Hz
RTTY|Shift|0040|u1|0|2|0=170 Hz,1=200 Hz,2=425 Hz
RTTY|Keying polarity|0041|u1|0|1|0=Normal,1=Reverse
Speech|Language|0042|u1|0|1|0=English,1=Japanese
Speech|Speed|0043|u1|0|1|0=Slow,1=Fast
Speech|Say the S meter level|0044|sw
Speech|Say the mode|0045|sw
Speech|Level|0046|u2|0|255|pct
Function|SPEECH/LOCK key|0047|u1|0|1|0=Speech / lock,1=Lock / speech
Function|Lock acts on|0048|u1|0|1|0=Main dial,1=Panel
Function|Memo pads|0049|u1|0|1|0=5,1=10
Function|Main dial auto tuning step|0050|u1|0|2|0=Off,1=Low,2=High
Function|Microphone up/down speed|0051|u1|0|1|0=Slow,1=Fast
Function|Quick clear of RIT and delta TX|0052|sw
Function|NOTCH key, SSB|0053|u1|0|2|0=Auto,1=Manual,2=Auto and manual
Function|NOTCH key, AM|0054|u1|0|2|0=Auto,1=Manual,2=Auto and manual
Function|SSB/CW synchronous tuning|0055|sw
Function|CW normal side|0056|u1|0|1|0=LSB,1=USB
Keys|VOX/BK-IN key|0057|u1|0|7|0=VOX/BK-IN,1=RX antenna,2=APF,3=Preset,4=Memory 1,5=Memory 2,6=Memory 3,7=Memory 4
Keys|AUTOTUNE key|0058|u1|0|7|0=Autotune,1=RX antenna,2=APF,3=Preset,4=Memory 1,5=Memory 2,6=Memory 3,7=Memory 4
Keys|Up key|0059|u1|0|8|0=Channel up,1=Channel down,2=RX antenna,3=APF,4=Preset,5=Memory 1,6=Memory 2,7=Memory 3,8=Memory 4
Keys|Down key|0060|u1|0|8|0=Channel up,1=Channel down,2=RX antenna,3=APF,4=Preset,5=Memory 1,6=Memory 2,7=Memory 3,8=Memory 4
Keys|Microphone UP key|0061|mic
Keys|Microphone DN key|0062|mic
Function|Screen capture with the power key|0063|sw
Function|Screen capture file|0064|u1|0|1|0=PNG,1=BMP
Function|Keyboard type|0065|u1|0|1|0=Ten-key,1=Full keyboard
Function|Full keyboard layout|0066|u1|0|2|0=English,1=German,2=French
Function|Calibration marker|0067|sw
Function|Reference frequency adjustment|0068|u2|0|255|pct
USB sound|Output|0069|u1|0|1|0=AF,1=IF
USB sound|AF output level|0070|u2|0|255|pct
USB sound|AF follows squelch|0071|sw
USB sound|Beeps and speech in the AF output|0072|sw
USB sound|IF output level|0073|u2|0|255|pct
ACC sound|Output|0074|u1|0|1|0=AF,1=IF
ACC sound|AF output level|0075|u2|0|255|pct
ACC sound|AF follows squelch|0076|sw
ACC sound|Beeps and speech in the AF output|0077|sw
ACC sound|IF output level|0078|u2|0|255|pct
LAN sound|Output|0079|u1|0|1|0=AF,1=IF
LAN sound|AF follows squelch|0080|sw
Modulation|USB level|0081|u2|0|255|pct
Modulation|ACC level|0082|u2|0|255|pct
Modulation|LAN level|0083|u2|0|255|pct
Modulation|Input with data mode off|0084|u1|0|5|0=MIC,1=USB,2=ACC,3=MIC and USB,4=MIC and ACC,5=LAN
Modulation|Input with data mode on|0085|u1|0|5|0=MIC,1=USB,2=ACC,3=MIC and USB,4=MIC and ACC,5=LAN
Keys|External keypad: voice|0086|sw
Keys|External keypad: keyer|0087|sw
Keys|External keypad: RTTY|0088|sw
Computer connection|CI-V transceive|0089|sw||||L
Computer connection|Transceive address, USB/LAN to REMOTE|0090|u2|0|223|num|L
Computer connection|CI-V output for an antenna|0091|sw
Computer connection|Echo back, USB (A)|0092|sw||||L
Computer connection|Echo back, USB (B)|0093|sw||||L
Computer connection|USB (B) is used for|0094|u1|0|1|0=RTTY decode,1=CI-V|L
Computer connection|SEND relay output|0095|sw
Computer connection|USB line that transmits|0096|u1|0|4|0=Off,1=USB (A) DTR,2=USB (A) RTS,3=USB (B) DTR,4=USB (B) RTS|L
Computer connection|USB line that keys CW|0097|u1|0|4|0=Off,1=USB (A) DTR,2=USB (A) RTS,3=USB (B) DTR,4=USB (B) RTS|L
Computer connection|USB line that keys RTTY|0098|u1|0|4|0=Off,1=USB (A) DTR,2=USB (A) RTS,3=USB (B) DTR,4=USB (B) RTS|L
Computer connection|PTT port|0099|u1|0|1|0=PTT input,1=PTT input and SEND output
Network|DHCP (after a restart)|0100|sw||||L
Network|IP address (after a restart)|0101|ip||||L
Network|IP address from DHCP|0102|ip||||L
Network|Subnet mask bits (after a restart)|0103|u1|1|30|num|L
Network|Default gateway (after a restart)|0104|ip||||L
Network|Primary DNS server (after a restart)|0105|ip||||L
Network|Secondary DNS server (after a restart)|0106|ip||||L
Network|Network name|0107|text|1|15||L
Network|Network control (after a restart)|0108|sw||||L
Network|Power off by network|0109|u1|0|1|0=Only shut down,1=Standby or shut down|L
Network|Control port, UDP|0110|port|1|65535|num|L
Network|Serial port, UDP|0111|port|1|65535|num|L
Network|Audio port, UDP|0112|port|1|65535|num|L
Network|Internet line|0113|u1|0|1|0=Fiber,1=ADSL or cable|L
Network|Radio's name on the network|0114|text|1|16||L
Display|Backlight|0115|u2|0|255|pct
Display|Background|0116|u1|0|1|0=Black,1=Blue
Display|Font|0117|u1|0|1|0=Square,1=Round
Display|Meter peak hold|0118|sw
Display|Memory names|0119|sw
Display|Popup, manual notch width|0120|sw
Display|Popup, passband tuning|0121|sw
Display|Popup, filter|0122|sw
Display|Screen saver|0123|u1|0|3|0=Off,1=15 min,2=30 min,3=60 min
Display|External display|0124|sw
Display|External display size|0125|u1|0|2|0=640x480,1=1024x768,2=1280x720
Display|External display sound|0126|sw
Display|Opening message|0127|sw
Display|My call|0128|text|0|10
Display|Power-on check|0129|sw
Display|Display language|0130|u1|0|1|0=English,1=Japanese
Display|System language|0131|u1|0|1|0=English,1=Japanese
Clock|Date|0132|date
Clock|Time|0133|time
Clock|Set by the internet (NTP)|0134|sw
Clock|NTP server|0135|text|1|64
Clock|UTC offset|0136|utc
Scope setup|Scope while transmitting|0137|sw
Scope setup|Max hold|0138|u1|0|2|0=Off,1=10 s,2=On
Scope setup|Center shows|0139|u1|0|2|0=Filter center,1=Carrier point,2=Carrier point (absolute)
Scope setup|Marker position|0140|u1|0|1|0=Filter center,1=Carrier point
Scope setup|Video bandwidth|0141|u1|0|1|0=Narrow,1=Wide
Scope setup|Averaging|0142|u1|0|3|0=Off,1=2,2=3,3=4
Scope setup|Waveform|0143|u1|0|1|0=Fill,1=Fill and line
Scope setup|Color, current|0144|rgb
Scope setup|Color, line|0145|rgb
Scope setup|Color, max hold|0146|rgb
Scope setup|Waterfall|0147|sw
Scope setup|Waterfall speed|0148|u1|0|2|0=Slow,1=Mid,2=Fast
Scope setup|Waterfall size|0149|u1|0|2|0=Small,1=Mid,2=Large
Scope setup|Waterfall peak color level|0150|u1|0|7|plus1
Scope setup|Hide the waterfall marker by itself|0151|sw
Scope setup|Audio scope waveform|0204|u1|0|1|0=Line,1=Fill
Scope setup|Audio scope color|0205|rgb
Scope setup|Audio scope waterfall|0206|sw
Scope setup|Oscilloscope color|0207|rgb
Keyer|Number style|0208|u1|0|4|0=Normal,1=190 as ANO,2=190 as ANT,3=90 as NO,4=90 as NT
Keyer|Count up, M1|0209|sw
Keyer|Count up, M2|0210|sw
Keyer|Count up, M3|0211|sw
Keyer|Count up, M4|0212|sw
Keyer|Count up, M5|0213|sw
Keyer|Count up, M6|0214|sw
Keyer|Count up, M7|0215|sw
Keyer|Count up, M8|0216|sw
Keyer|Present number|0217|u2|1|9999|num
Keyer|Side tone level|0218|u2|0|255|pct
Keyer|Side tone level limit|0219|sw
Keyer|Repeat time|0220|u1|1|60|sec
Keyer|Dot/dash ratio|0221|u1|28|45|ratio
Keyer|Rise time|0222|u1|0|3|0=2 ms,1=4 ms,2=6 ms,3=8 ms
Keyer|Paddle polarity|0223|u1|0|1|0=Normal,1=Reverse
Keyer|Key type|0224|u1|0|2|0=Straight,1=Bug,2=Paddle
Keyer|Microphone up/down keys as a keyer|0225|sw
Keyer|Show decoded text|0226|sw
Keyer|Japanese Morse decode|0227|sw
RTTY|FFT averaging|0228|u1|0|3|0=Off,1=2,2=3,3=4
RTTY|FFT color|0229|rgb
RTTY|Decode USOS|0230|sw
RTTY|Decode new line|0231|u1|0|1|0=CR LF or CR+LF,1=CR+LF
RTTY|Transmit USOS|0232|sw
RTTY|Text color, receive|0233|rgb
RTTY|Text color, transmit|0234|rgb
RTTY|Count up, RT1|0235|sw
RTTY|Count up, RT2|0236|sw
RTTY|Count up, RT3|0237|sw
RTTY|Count up, RT4|0238|sw
RTTY|Count up, RT5|0239|sw
RTTY|Count up, RT6|0240|sw
RTTY|Count up, RT7|0241|sw
RTTY|Count up, RT8|0242|sw
RTTY|Present number|0243|u2|1|9999|num
RTTY|Decode log|0244|sw
RTTY|Decode log file|0245|u1|0|1|0=Text,1=HTML
RTTY|Decode log time stamp|0246|sw
RTTY|Decode log time|0247|u1|0|1|0=Local,1=UTC
RTTY|Decode log frequency stamp|0248|sw
CW decode|FFT color|0249|rgb
CW decode|Signal level color|0250|rgb
CW decode|Text color, receive|0251|rgb
CW decode|Text color, transmit|0252|rgb
Scan|Speed|0253|u1|0|1|0=Slow,1=Fast
Scan|Resume|0254|sw
Voice transmit|Level|0255|u2|0|255|pct
Voice transmit|Auto monitor|0256|sw
Voice transmit|Repeat time|0257|u1|1|15|sec
Recorder|Transmit audio|0258|u1|0|1|0=Direct,1=Monitor
Recorder|Record receive|0259|u1|0|1|0=Always,1=When squelch opens
Recorder|Split the file|0260|sw
Recorder|Record when transmitting starts|0261|sw
Recorder|Seconds kept from before|0262|u1|0|3|0=Off,1=5 s,2=10 s,3=15 s
Recorder|Player skip time|0263|u1|0|3|0=3 s,1=5 s,2=10 s,3=30 s
Function|KEYER/DECODE key|0264|u1|0|2|0=Select screen,1=Keyer,2=Decode
Function|Noise blanker depth|0265|u1|0|9|plus1
Function|Noise blanker width|0266|u2|0|255|pct1
Function|VOX delay|0267|u1|0|20|tenth
Function|VOX voice delay|0268|u1|0|3|0=Off,1=Short,2=Mid,3=Long
Function|Audio peak filter type|0269|u1|0|1|0=Sharp,1=Soft
Function|Audio peak filter level|0270|u1|0|6|db
)X";
