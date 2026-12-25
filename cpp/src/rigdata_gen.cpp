// Made from the rig files of wfview (https://wfview.org, GPL v3): memory layouts, antennas and menu numbers of Icom radios
#include "rigctl.h"
const std::vector<RigModelData> RIG_MODEL_DATA = {
    {"Icom IC-7300MKII", "%1.2b %3.1d %4.5f %9.1g %10.1h %11.1k %12.3n %15.3o %18.5F %23.1G %24.1H %25.1K %26.3N %29.3O %32.16z", 1, 101, 0, true, "", R"X()X"},
    {"Icom IC-7300", "%1.2b %3.1d %4.5f %9.1g %10.1h %11.1k %12.3n %15.3o %18.5F %23.1G %24.1H %25.1K %26.3N %29.3O %32.10z", 1, 101, 0, true, "", R"X(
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
Tone, transmit|SSB: bass|0012|u1|0|10|tone5
Tone, transmit|SSB: treble|0013|u1|0|10|tone5
Tone, transmit|AM: bass|0017|u1|0|10|tone5
Tone, transmit|AM: treble|0018|u1|0|10|tone5
Tone, transmit|FM: bass|0019|u1|0|10|tone5
Tone, transmit|FM: treble|0020|u1|0|10|tone5
Split|Quick split|0030|sw
Computer connection|CI-V output for an antenna|0061|sw
Modulation|ACC1 level|0064|u2|0|255|pct
Modulation|USB level|0065|u2|0|255|pct
Modulation|Input with data mode off|0066|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U
Modulation|Input with data mode 1|0067|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U
Computer connection|CI-V transceive|0071|sw||||L
Clock|Date|0094|date
Clock|Time|0095|time
Clock|UTC offset|0096|utc
Scope edges|0.03 - 1.6 MHz, edge 1|0112|edge
Scope edges|0.03 - 1.6 MHz, edge 2|0113|edge
Scope edges|0.03 - 1.6 MHz, edge 3|0114|edge
Scope edges|1.6 - 2 MHz, edge 1|0115|edge
Scope edges|1.6 - 2 MHz, edge 2|0116|edge
Scope edges|1.6 - 2 MHz, edge 3|0117|edge
Scope edges|2 - 6 MHz, edge 1|0118|edge
Scope edges|2 - 6 MHz, edge 2|0119|edge
Scope edges|2 - 6 MHz, edge 3|0120|edge
Scope edges|6 - 8 MHz, edge 1|0121|edge
Scope edges|6 - 8 MHz, edge 2|0122|edge
Scope edges|6 - 8 MHz, edge 3|0123|edge
Scope edges|8 - 11 MHz, edge 1|0124|edge
Scope edges|8 - 11 MHz, edge 2|0125|edge
Scope edges|8 - 11 MHz, edge 3|0126|edge
Scope edges|11 - 15 MHz, edge 1|0127|edge
Scope edges|11 - 15 MHz, edge 2|0128|edge
Scope edges|11 - 15 MHz, edge 3|0129|edge
Scope edges|15 - 20 MHz, edge 1|0130|edge
Scope edges|15 - 20 MHz, edge 2|0131|edge
Scope edges|15 - 20 MHz, edge 3|0132|edge
Scope edges|20 - 22 MHz, edge 1|0133|edge
Scope edges|20 - 22 MHz, edge 2|0134|edge
Scope edges|20 - 22 MHz, edge 3|0135|edge
Scope edges|22 - 26 MHz, edge 1|0136|edge
Scope edges|22 - 26 MHz, edge 2|0137|edge
Scope edges|22 - 26 MHz, edge 3|0138|edge
Scope edges|26 - 30 MHz, edge 1|0139|edge
Scope edges|26 - 30 MHz, edge 2|0140|edge
Scope edges|26 - 30 MHz, edge 3|0141|edge
Scope edges|30 - 45 MHz, edge 1|0142|edge
Scope edges|30 - 45 MHz, edge 2|0143|edge
Scope edges|30 - 45 MHz, edge 3|0144|edge
Scope edges|45 - 60 MHz, edge 1|0145|edge
Scope edges|45 - 60 MHz, edge 2|0146|edge
Scope edges|45 - 60 MHz, edge 3|0147|edge
Scope edges|60 - 74.8 MHz, edge 1|0148|edge
Scope edges|60 - 74.8 MHz, edge 2|0149|edge
Scope edges|60 - 74.8 MHz, edge 3|0150|edge
Function|Noise blanker depth|0189|u1|0|9|plus1
Function|Noise blanker width|0190|u2|0|255|pct1
Function|VOX delay|0191|u1|0|20|tenth)X"},
    {"Icom IC-705", "%1.2a %3.2b %5.1d %6.5f %11.1g %12.1h %13.1i %14.1j %15.1m %16.3n %19.3o %22.1p %23.2q %25.1r %26.3s %29.8t %37.8u %45.8v %53.5F %58.1G %59.1H %60.1I %61.1J %62.1M %63.3N %66.3O %69.1P %70.2Q %72.1R %73.3S %76.8T %84.8U %92.8V %100.16z", 0, 99, 100, true, "", R"X(
Split|Quick split|0045|sw
Computer connection|CI-V transceive|0112|sw||||L
Modulation|USB level|0116|u2|0|255|pct
Modulation|LAN level|0117|u2|0|255|pct
Modulation|Input with data mode off|0118|u1|0|99|0=MIC,1=USB,2=M/U,3=WLAN
Modulation|Input with data mode 1|0119|u1|0|99|0=MIC,1=USB,2=M/U,3=WLAN
Clock|Date|0165|date
Clock|Time|0166|time
Clock|UTC offset|0170|utc
Keyer|Dot/dash ratio|0252|u1|28|45|ratio)X"},
    {"Icom IC-7610", "%1.2b %3.1c %4.5f %9.1g %10.1h %11.1k %12.3n %15.3o %18.10z", 1, 101, 1, true, "ANT 1,ANT 2", R"X(
Function|Quick dual watch|0032|sw
Split|Quick split|0033|sw
Modulation|USB level|0089|u2|0|255|pct
Modulation|LAN level|0090|u2|0|255|pct
Modulation|Input with data mode off|0091|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Modulation|Input with data mode 1|0092|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Modulation|Input with data mode 2|0093|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Modulation|Input with data mode 3|0094|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Computer connection|CI-V transceive|0112|sw||||L
Clock|Date|0158|date
Clock|Time|0159|time
Clock|UTC offset|0162|utc
Keyer|Dot/dash ratio|0228|u1|28|45|ratio
Function|Noise blanker depth|0290|u1|0|9|plus1
Function|Noise blanker width|0291|u2|0|255|pct1)X"},
    {"Icom IC-7760", "%1.2b %3.1c %4.5f %9.1g %10.1h %11.1k %12.3n %15.3o %18.10z", 1, 99, 1, true, "ANT 1,ANT 2,ANT 3,ANT 4", R"X(
Function|Quick dual watch|0057|sw
Split|Quick split|0058|sw
Modulation|USB level|0125|u2|0|255|pct
Modulation|LAN level|0128|u2|0|255|pct
Modulation|Input with data mode off|0129|u1|0|99|0=MIC,1=USB,2=LINE,3=ACC,4=M/U,5=M/L,6=M/A,7=MUA,8=MLA,9=LAN
Modulation|Input with data mode 1|0130|u1|0|99|0=MIC,1=USB,2=LINE,3=ACC,4=M/U,5=M/L,6=M/A,7=MUA,8=MLA,9=LAN
Modulation|Input with data mode 2|0131|u1|0|99|0=MIC,1=USB,2=LINE,3=ACC,4=M/U,5=M/L,6=M/A,7=MUA,8=MLA,9=LAN
Modulation|Input with data mode 3|0132|u1|0|99|0=MIC,1=USB,2=LINE,3=ACC,4=M/U,5=M/L,6=M/A,7=MUA,8=MLA,9=LAN
Computer connection|CI-V transceive|0150|sw||||L
Clock|Date|0200|date
Clock|Time|0201|time
Clock|UTC offset|0204|utc
Keyer|Dot/dash ratio|0289|u1|28|45|ratio
Function|Noise blanker depth|0363|u1|0|9|plus1
Function|Noise blanker width|0364|u2|0|255|pct1)X"},
    {"Icom IC-7851 / IC-7850", "%1.2b %3.1c %4.5f %9.1g %10.1h %11.1k %12.3n %15.3o %18.10z", 1, 101, 1, true, "ANT 1,ANT 2,ANT 3,ANT 4", R"X(
Split|Quick split|0033|sw
Modulation|ACC1 level|0058|u2|0|255|pct
Modulation|ACC2 level|0059|u2|0|255|pct
Modulation|USB level|0061|u2|0|255|pct
Modulation|LAN level|0062|u2|0|255|pct
Modulation|Input with data mode off|0063|u1|0|99|0=MIC,0=M/U,1=ACCA,2=ACCB,3=M/AA,4=M/AB,5=A/B,6=M/A/B,7=SPD,8=USB,9=LAN
Modulation|Input with data mode 1|0064|u1|0|99|0=MIC,0=M/U,1=ACCA,2=ACCB,3=M/AA,4=M/AB,5=A/B,6=M/A/B,7=SPD,8=USB,9=LAN
Modulation|Input with data mode 2|0065|u1|0|99|0=MIC,0=M/U,1=ACCA,2=ACCB,3=M/AA,4=M/AB,5=A/B,6=M/A/B,7=SPD,8=USB,9=LAN
Modulation|Input with data mode 3|0066|u1|0|99|0=MIC,0=M/U,1=ACCA,2=ACCB,3=M/AA,4=M/AB,5=A/B,6=M/A/B,7=SPD,8=USB,9=LAN
Clock|Date|0095|date
Clock|Time|0096|time
Clock|UTC offset|0101|utc
Function|Quick dual watch|0112|sw
Computer connection|CI-V transceive|0155|sw||||L
Keyer|Dot/dash ratio|0251|u1|28|45|ratio)X"},
    {"Icom IC-7600", "%1.2b %3.1d %4.5f %9.1g %10.1h %11.1i %12.5F %17.1G %18.1H %19.1I", 1, 101, 0, false, "ANT 1,ANT 2", R"X()X"},
    {"Icom IC-7200", "%1.2b %3.1d %4.5f %9.1g %10.1h %11.1i %12.5F %17.1G %18.1H %19.1I", 1, 201, 0, false, "", R"X()X"},
    {"Icom IC-7100", "", 0, 0, 5, false, "", R"X(
Split|Quick split|0015|sw
Modulation|ACC1 level|0087|u2|0|255|pct
Modulation|USB level|0089|u2|0|255|pct
Modulation|Input with data mode off|0090|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB
Modulation|Input with data mode 1|0091|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB
Computer connection|CI-V transceive|0095|sw||||L
Clock|Date|0120|date
Clock|Time|0121|time
Clock|UTC offset|0123|utc)X"},
    {"Icom IC-9700", "%1.1a %2.2b %4.1c %5.5f %10.1g %11.1h %12.1i %13.1j %14.1m %15.3n %18.3o %21.1p %22.2q %24.1r %25.3s %28.8t %36.8u %44.8v %52.16z", 1, 107, 3, true, "", R"X(
Split|Quick split|0043|sw
Modulation|ACC1 level|0112|u2|0|255|pct
Modulation|USB level|0113|u2|0|255|pct
Modulation|LAN level|0114|u2|0|255|pct
Modulation|Input with data mode off|0115|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Modulation|Input with data mode 1|0116|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB,4=M/U,5=LAN
Computer connection|CI-V transceive|0127|sw||||L
Clock|Date|0179|date
Clock|Time|0180|time
Clock|UTC offset|0184|utc
Keyer|Dot/dash ratio|0224|u1|28|45|ratio)X"},
    {"Icom IC-905", "%1.2a %3.2b %5.1d %6.6f %12.1g %13.1h %14.1i %15.1j %16.1m %17.3n %20.3o %23.1p %24.2q %26.1r %27.3s %30.8t %38.8u %46.8v %54.16z", 0, 99, 100, true, "", R"X(
Split|Quick split|0046|sw
Modulation|USB level|0124|u2|0|255|pct
Modulation|LAN level|0125|u2|0|255|pct
Modulation|Input with data mode off|0126|u1|0|99|0=MIC,1=USB,2=M/U,3=LAN
Modulation|Input with data mode 1|0127|u1|0|99|0=MIC,1=USB,2=M/U,3=LAN
Computer connection|CI-V transceive|0142|sw||||L
Clock|Date|0179|date
Clock|Time|0180|time
Clock|UTC offset|0184|utc)X"},
    {"Icom IC-9100", "", 0, 0, 4, false, "ANT 1,ANT 2", R"X(
Split|Quick split|0014|sw
Modulation|USB level|0054|u2|0|255|pct
Modulation|Input with data mode off|0056|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB
Modulation|Input with data mode 1|0057|u1|0|99|0=MIC,1=ACC,2=M/A,3=USB
Computer connection|CI-V transceive|0058|sw||||L
Keyer|Dot/dash ratio|0099|u1|28|45|ratio)X"},
    {"Icom IC-746PRO / IC-7400", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-746", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-756PROIII", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-756PROII", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-756PRO", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-756", "", 0, 0, 0, false, "ANT1,ANT2", R"X()X"},
    {"Icom IC-R8600 (receiver)", "%1.2a %3.2b %5.1c %6.5f %11.1g %12.1h %13.1D %14.4s %18.4w %22.2x %24.1y %25.1+ %26.16z %42.8Z", 0, 99, 99, true, "", R"X(
Computer connection|CI-V transceive|0092|sw||||L
Clock|Date|0131|date
Clock|Time|0132|time
Clock|UTC offset|0135|utc)X"},
};
