#!/usr/bin/env bash
# Test of the Linux package on a GitHub computer. Pictures and logs go to out/.
set -u
mkdir -p out work; gh release download "$1" -R "$GITHUB_REPOSITORY" -p OpenLogBook-Linux.tar.gz -D work || exit 1
bash linux/test/modules.sh; tar -xzf work/OpenLogBook-Linux.tar.gz -C work; cp -r work/contest work/OpenLogBook/; ls -la work/OpenLogBook; cd work/OpenLogBook; P=$PWD; cd - >/dev/null
W="$HOME/.local/share/openlogbook/wine"
sql() { sqlite3 "$P/data/$1" "$2"; }
shot() { import -window root "out/$1.png"; echo "shot $1"; }
wins() { xdotool search --onlyvisible --name . 2>/dev/null | while read -r w; do echo "   $(xdotool getwindowname "$w") $(xdotool getwindowgeometry "$w" | tr '\n' ' ')"; done | sort -u; }
stop() { WINEPREFIX=$W wineserver -k; sleep 2; }
command -v sqlite3 >/dev/null || sudo apt-get install -yq sqlite3 >/dev/null
if [ "${2:-}" = nowine ]; then "$P/openlogbook.sh"; echo "exit $?"; "$P/openlogbook.sh" --help; "$P/openlogbook.sh" --ports; rm -rf work; exit 0; fi
sudo tee /usr/local/bin/xdg-open >/dev/null <<'X'
#!/bin/sh
echo "$@" >> /tmp/opened.txt
X
sudo chmod 755 /usr/local/bin/xdg-open
wine --version; fc-list : family | sort -u | head -40
sudo modprobe cdc_acm 2>/dev/null; python3 linux/test/fakerig.py /dev/ttyUSB0 & sleep 2
"$P/openlogbook.sh" --ports; "$P/openlogbook.sh" --menu; cat ~/.local/share/applications/openlogbook.desktop
# a sound card that is not there, for Voice Key: what it plays is recorded
sudo apt-get install -yq pulseaudio pulseaudio-utils >/dev/null 2>&1; pulseaudio --start --exit-idle-time=-1 2>&1 | tail -2; pactl load-module module-null-sink sink_name=spk sink_properties=device.description=Speaker; pactl set-default-sink spk; pactl list short sinks
export DISPLAY=:9; Xvfb :9 -screen 0 1600x1000x24 >/dev/null 2>&1 & sleep 2; export DISPLAY=:9; openbox >/dev/null 2>&1 & sleep 1
echo "== first start"; date; WINEDEBUG=err+all,fixme-all "$P/openlogbook.sh" > out/wine1.log 2>&1 &
for i in $(seq 60); do sleep 2; xdotool search --onlyvisible --name OpenLogBook >/dev/null 2>&1 && break; done; date; shot 1-splash; sleep 12; shot 2-welcome; wins
ls -la "$W/dosdevices"; grep -iA12 serialcomm "$W/system.reg"; cat "$W/openlogbook.reg"
stop; ls -la "$P/data"
sql config.db "INSERT OR REPLACE INTO settings VALUES('station_callsign','N0CALL'),('my_gridsquare','FN31pr'),('rig_type','cat'),('cat_model','Icom IC-7300MKII'),('cat_port','COM11'),('cat_baud','115200');"
echo "== second start"; WINEDEBUG=err+all,fixme-all "$P/openlogbook.sh" > out/wine2.log 2>&1 &
sleep 16; shot 3-main; wins
click() { xdotool mousemove --sync "$1" "$2" click 1; sleep "${3:-1}"; }
click 836 569 3; xdotool search --onlyvisible --name '^OpenLogBook$' >/dev/null 2>&1 && click 836 600 1   # No, on the question about downloading (its place differs); a click after it has closed would open CW Decode
main=$(xdotool search --onlyvisible --name '^OpenLogBook [0-9]' | tail -1)
for i in $(seq 60); do sleep 5; [ "$(sql callbook.db "select count(*) from meta where key like '%_updated'")" = 4 ] && break; done
sleep 8; shot 5-lists; sql callbook.db "select * from meta where key like '%count' or key like '%updated'"
click 160 105; xdotool type --delay 80 W1AW; sleep 1; xdotool key Tab; sleep 4; shot 6-lookup
xdotool key ctrl+Return; sleep 3; click 160 105; xdotool type --delay 80 'G4ABC/P'; xdotool key Tab; sleep 3; xdotool key ctrl+Return; sleep 3; shot 7-logged
sql log.db "select * from qso" | head -5
click 160 105; xdotool type VE3RAC; xdotool key Tab; sleep 2; click 488 490 4; xdotool key F6; sleep 6; shot 8-map; wins; click 1273 46 5; shot 8-online; xdotool search --name "OpenLogBook Map" windowactivate --sync; xdotool key alt+F4; sleep 1; xdotool windowactivate --sync "$main"; sleep 1; wins
click 64 168; xdotool key ctrl+a; xdotool type 7.074; xdotool key Return; sleep 3; shot 9-tuned
touch /tmp/tx; sleep 4; shot 18-tx; rm /tmp/tx; sleep 2   # SWR and the peak
xdotool mousemove --sync 900 18 click --repeat 2 --delay 80 1; sleep 4; shot 19-maximized; wins; xdotool click --repeat 2 --delay 80 1; sleep 3; shot 19-restored; xdotool windowactivate --sync "$main"
click 608 587 9; wins; shot 20-rig; touch /tmp/nofilter; sleep 6; shot 20-rig-nofilter; rm /tmp/nofilter   # Rig Control, and with a radio that names no filter
r=$(xdotool search --onlyvisible --name '^Rig Control - ' | tail -1); [ -n "$r" ] && xdotool windowactivate --sync "$r" key alt+F4; sleep 2; xdotool windowactivate --sync "$main"; sleep 1
# Voice Key: message 1 (a 1000 Hz tone) on the computer's speaker, with the Online Logs menu before it
click 243 41 1; shot 25-online-menu; xdotool key Escape Escape; sleep 1
mkdir -p "$P/data/Voice Key"; python3 -c "
import wave,math,struct,sys
w=wave.open(sys.argv[1],'wb');w.setnchannels(1);w.setsampwidth(2);w.setframerate(16000)
w.writeframes(b''.join(struct.pack('<h',int(6000*math.sin(2*math.pi*1000*i/16000))) for i in range(48000)))" "$P/data/Voice Key/Message 1.wav"
xdotool windowactivate --sync "$main"; click 690 587 4; v=$(xdotool search --onlyvisible --name '^Voice Key' | tail -1)
if [ -n "$v" ]; then
  wins; timeout 9 parec -d spk.monitor --rate=16000 --channels=1 --format=s16le out/listen.raw & sleep 2; xdotool windowactivate --sync "$v" key ctrl+F1; sleep 1.5; shot 25-voice-listen; sleep 6; shot 25-voice
  python3 -c "
import array,math
a=array.array('h',open('out/listen.raw','rb').read());on=[i for i,x in enumerate(a) if abs(x)>200]
z=sum(1 for i in range(on[0],on[-1]) if a[i]<0<=a[i+1]) if on else 0
print('voice key heard: %.2f s, %.0f Hz, top %d'%((on[-1]-on[0])/16000,z*16000/(on[-1]-on[0]),max(a)) if on else 'voice key heard: NOTHING')"
  # the Compression dial: 8 up with the wheel, then the first equalizer dial turned with the button held
  xdotool mousemove --window "$v" 47 247 click --repeat 8 --delay 80 4; sleep .5; xdotool mousemove --window "$v" 221 230 mousedown 1; for x in 215 209 205 204; do xdotool mousemove --window "$v" $x $((230+(221-x))); sleep .1; done; xdotool mouseup 1; sleep 1.5; shot 25-voice-dials
  echo "dials: $(sql config.db "select group_concat(key||'='||value,' ') from settings where key in ('voicekey_compression','voicekey_eq')")"
  rm -f out/listen.raw; xdotool windowactivate --sync "$v" key alt+F4; sleep 2; xdotool windowactivate --sync "$main"; sleep 1
else echo "voice key window: NONE"; fi
xdotool key Escape; sleep 1; xdotool key F3; sleep 2; t=$(xdotool search --onlyvisible --name '^Spot ' | tail -1); echo "spot window: $([ -n "$t" ] && xdotool getwindowname "$t" || echo NONE)"; shot 26-spot; [ -n "$t" ] && xdotool windowactivate --sync "$t" key alt+F4; sleep 1; xdotool windowactivate --sync "$main"; sleep 1   # nothing is sent; Esc first, because Alt+F4 can leave the menu bar active in Wine
xdotool key Escape; sleep 1; xdotool key F1; sleep 4; shot 10-guide
xdotool key shift+Tab; xdotool type 'yellow line'; sleep 3; shot 10-guide-map   # a topic with a picture
xdotool key ctrl+a; xdotool type 'Straight up is'; sleep 3; shot 10-guide-voice
xdotool key Escape; sleep 1
# View > New Contact layout > Design layouts: IOTA dragged off the picture, saved and used
xdotool windowactivate --sync "$main"; xdotool key Escape; sleep 1; xdotool key F10; sleep .5; xdotool key --delay 150 Right Right Down Right Down Return; sleep 3; l=$(xdotool search --onlyvisible --name '^New Contact layout' | tail -1)
if [ -n "$l" ]; then
  xdotool mousemove --window "$l" 760 170; sleep .3; xdotool mousedown 1; for x in 800 900 1000 1050; do xdotool mousemove --window "$l" $x 200; sleep .2; done; xdotool mouseup 1; sleep 1; shot 17-layout
  xdotool mousemove --window "$l" 1000 616 click 1; sleep 2; xdotool type Parks; xdotool key Return; sleep 3; shot 17-layout-used; sql config.db "select value from settings where key='form_layout'"
else echo "layout window: NONE"; fi
click 347 41 1; shot 11-menu; xdotool key Escape Escape; sleep 1; click 437 41 1; xdotool key Down Return; sleep 3; shot 12-settings; for t in 1 2 3 4; do xdotool key ctrl+Tab; sleep 1; shot 12-settings$t; done; xdotool key Escape; sleep 2
click 183 41 1; xdotool key Up Up; shot 13-tools; xdotool key Escape Escape; sleep 1
# Contest is the 9th menu, the modules come first in it: ARRL Field Day, ARRL RTTY Roundup Contest, North American QSO Party, RAC Winter Contest, School Club Roundup, Weekly RTTY Test, Winter Field Day, then State QSO Parties (its first is opened on Ubuntu 22.04, the RTTY Roundup on 24.04)
xdotool windowactivate --sync "$main"; xdotool key F10 Right Right Right Right Right Right Right Right Down; grep -q 22.04 /etc/os-release && xdotool key Down Down Down Down Down Down Down Right; grep -q 24.04 /etc/os-release && xdotool key Down; sleep 1; xdotool key Return; sleep 6
echo "contest window: $(xdotool search --onlyvisible --name 'module [0-9]' getwindowname || echo NONE)"; shot 13-contest; wins
xdotool key Escape; sleep 1; c=$(xdotool search --onlyvisible --name 'module [0-9]' | tail -1); [ -n "$c" ] && xdotool windowactivate --sync "$c" key alt+F4; sleep 1; xdotool windowactivate --sync "$main"; sleep 1
click 300 680; click 930 630 5; shot 14-qsl; wins; xdotool key Escape; sleep 1
wineprobe() { WINEPREFIX=$W WINEDLLOVERRIDES="mscoree,mshtml=" WINEDEBUG=-all wine "$@"; }
echo '<html>hi</html>' > "$P/data/t.html"; (cd "$P/data"; wineprobe start t.html; wineprobe start .); sleep 4; wins; shot 15-folder
wineprobe reg query 'HKLM\\HARDWARE\\DEVICEMAP\\SERIALCOMM'
echo "opened on Linux:"; cat /tmp/opened.txt
xdotool windowactivate --sync "$main" 2>/dev/null; xdotool key alt+F4; sleep 6; shot 16-closed; pgrep -a openlogbook; ls "$P/data" "$P/data/backups" 2>/dev/null
noq() { q=$(xdotool search --onlyvisible --name '^OpenLogBook$' 2>/dev/null | tail -1); [ -n "$q" ] && { echo "question closed"; xdotool windowactivate --sync "$q" key n; sleep 2; }; }   # the question about downloading, when a list could not be fetched
# File > Open with a copy of the log, then the dark version of the colors
stop; mkdir -p "$P/other"; sql log.db ".backup '$P/other/Club log.db'"; sql log.db "delete from qso where id=(select max(id) from qso)"; sql config.db "INSERT OR REPLACE INTO settings VALUES('color_dark','1');"
WINEDEBUG=err+all,fixme-all "$P/openlogbook.sh" > out/wine3.log 2>&1 &
sleep 16; noq; shot 21-dark; main=$(xdotool search --onlyvisible --name '^OpenLogBook [0-9]' | tail -1); xdotool windowactivate --sync "$main"; click 160 105; xdotool type --delay 80 W1AW; xdotool key Tab; sleep 4; shot 21-dark-lookup; xdotool key Escape; sleep 1; click 160 105; xdotool type --delay 80 J6/W1AW/P; xdotool key Tab; sleep 4; shot 21-prefix; xdotool key Escape; sleep 1
click 437 41 1; shot 21-dark-menu; xdotool key Down Return; sleep 3; shot 21-dark-settings; for t in 345 447 577 657; do click $t 186 2; shot 21-dark-settings$t; done; xdotool key Escape; sleep 2
xdotool windowactivate --sync "$main"; xdotool key F1; sleep 4; shot 21-dark-guide; xdotool key Escape; sleep 1; xdotool windowactivate --sync "$main"; click 608 587 9; shot 21-dark-rig
v=$(xdotool search --onlyvisible --name '^Rig Control - ' | tail -1); [ -n "$v" ] && xdotool windowactivate --sync "$v" key alt+F4; sleep 2; xdotool windowactivate --sync "$main"; click 690 587 4; shot 21-dark-voice; v=$(xdotool search --onlyvisible --name '^Voice Key' | tail -1); [ -n "$v" ] && xdotool windowactivate --sync "$v" key alt+F4; sleep 2
r=$(xdotool search --onlyvisible --name '^Rig Control - ' | tail -1); [ -n "$r" ] && xdotool windowactivate --sync "$r" key alt+F4; sleep 2; xdotool windowactivate --sync "$main"; sleep 1
xdotool key Escape; sleep 1; xdotool key F10; sleep .5; xdotool key --delay 150 Down Return; sleep 4; shot 22-open; xdotool type --delay 60 "Z:$(echo "$P/other/Club log.db" | tr / '\\')"; sleep 1; xdotool key Return; sleep 16; noq; shot 22-opened; wins
main=$(xdotool search --onlyvisible --name '^OpenLogBook [0-9]' | tail -1); xdotool windowactivate --sync "$main"; xdotool key Escape; sleep 1; xdotool key F10; sleep .5; xdotool key --delay 150 Down Down Return; sleep 16; noq; shot 22-usual; wins
main=$(xdotool search --onlyvisible --name '^OpenLogBook [0-9]' | tail -1); xdotool windowactivate --sync "$main"; xdotool key F10 Right Right; for k in 1 2 3 4 5; do xdotool key Down; done; xdotool key Right Up Return; sleep 3; shot 23-light; echo "dark now: $(sql config.db "select value from settings where key='color_dark'")"
# Tools > Net Logs: a net with check-ins, a note typed into its cell, check-out, and closing the net
xdotool key Escape; sleep 1; xdotool key F10; sleep .5; xdotool key --delay 150 Right Right Right Right Right Down Down Down Return; sleep 4; n=$(xdotool search --onlyvisible --name '^Net Logs' | tail -1)
if [ -n "$n" ]; then
  xdotool type --delay 60 "Tuesday Night Net"; xdotool key Tab Tab Tab Tab Tab; xdotool type --delay 60 "Topic: antennas"; xdotool key Tab; sleep 1
  xdotool type --delay 60 "W1AW,G4ABC"; xdotool key Return; sleep 5; xdotool type --delay 60 "VE3RAC"; xdotool key Tab space Tab; xdotool type --delay 60 "has traffic"; xdotool key Return; sleep 5; shot 24-net
  eval "$(xdotool getwindowgeometry --shell "$n")"; click $((X+690)) $((Y+326)) .1; xdotool click 1; sleep 1; xdotool type --delay 60 "first in"; shot 24-net-cell; xdotool key Return; sleep 1
  click $((X+490)) $((Y+326)) .1; xdotool click 1; sleep 1; xdotool type 3; xdotool key Return; sleep 1   # three messages
  click $((X+1018)) $((Y+277)) 2; shot 24-net-out
  xdotool key ctrl+t; sleep 3; shot 24-net-text; xdotool key Escape; sleep 1
  xdotool key ctrl+p; sleep 4; xdotool key ctrl+a; xdotool type --delay 60 "Z:$(echo "$PWD/out/net.pdf" | tr / '\\')"; sleep 1; shot 24-net-save; xdotool key Return; sleep 3; shot 24-net-pdf; xdotool key n; sleep 2; ls -la out/net.pdf
  xdotool key ctrl+o; sleep 3; shot 24-net-sessions; wins; xdotool key Escape; sleep 1
  sql NetLogs.db "select name,freq,mode,started,ended,notes,weather,solar from net_session"; sql NetLogs.db "select call,name,location,traffic,time_in,time_out,note,sources from net_checkin"
  xdotool windowactivate --sync "$n"; xdotool key F10; sleep .5; xdotool key --delay 150 Down Down Down Down Down Down; shot 24-net-menu; xdotool key Return; sleep 2   # File > Lock session
  click $((X+930)) $((Y+277)) 2; shot 24-net-lock; xdotool key Return; sleep 1; xdotool key ctrl+o; sleep 3; shot 24-net-locked; xdotool key Escape; sleep 1
  echo "session locked: $(sql NetLogs.db "select locked from net_session")"
  # a new session in FM: Offset and PL Tone, and Enter in Note
  xdotool windowactivate --sync "$n" key ctrl+n; sleep 1; xdotool type --delay 60 "FM Net"; xdotool key Tab Tab; sleep .5; xdotool key ctrl+a; xdotool type --delay 60 FM; xdotool key Tab; xdotool type --delay 60 -- "-0.6"; xdotool key Tab; xdotool type --delay 60 "D023N"
  xdotool key Tab Tab Tab Tab; sleep .5; xdotool type --delay 60 K1ABC; xdotool key Tab Tab; xdotool type --delay 60 mobile; xdotool key Return; sleep 4; shot 24-net-fm
  echo "fm net: $(sql NetLogs.db "select s.name,s.mode,s.tx_offset,s.pl_tone,c.call,c.note from net_session s join net_checkin c on c.session_id=s.id order by c.id desc limit 1")"
  xdotool windowactivate --sync "$n" key alt+F4; sleep 2; xdotool windowactivate --sync "$main"
else echo "net logs window: NONE"; fi
xdotool key alt+F4; sleep 6; pgrep -a openlogbook
cat out/rig.log | head -20; sort out/wine2.log | uniq -c | sort -rn | head -30
stop; exit 0
