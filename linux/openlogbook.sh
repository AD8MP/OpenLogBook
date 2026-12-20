#!/usr/bin/env bash
# Starts OpenLogBook on Linux. The program itself is openlogbook.exe, run by Wine (https://www.winehq.org).
# Wine gets a folder of its own for OpenLogBook, so nothing you already use Wine for is touched.
#   ./openlogbook.sh              start the program
#   ./openlogbook.sh --ports      show which COM number each USB serial port has
#   ./openlogbook.sh --menu       add OpenLogBook to the applications menu
#   ./openlogbook.sh --reset      set up the Wine folder again (the log is not touched)
set -u
here="$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)"
export WINEPREFIX="${OPENLOGBOOK_WINE:-${XDG_DATA_HOME:-$HOME/.local/share}/openlogbook/wine}"
export WINEARCH=win64 WINEDEBUG="${WINEDEBUG:--all}"
# no offers to download Mono or Gecko (the program needs neither) and no file types taken over
export WINEDLLOVERRIDES="${WINEDLLOVERRIDES:+$WINEDLLOVERRIDES;}mscoree,mshtml=;winemenubuilder.exe=d"
setup_version=1

say() {   # on the terminal, and in a window when started from a menu
    printf '%s\n' "$1" >&2
    [ -t 2 ] && return
    if command -v zenity >/dev/null; then zenity --error --no-markup --title=OpenLogBook --text="$1" 2>/dev/null
    elif command -v kdialog >/dev/null; then kdialog --title OpenLogBook --error "$1" 2>/dev/null
    elif command -v xmessage >/dev/null; then xmessage "$1"; fi
}

# The program sees USB serial ports as COM11, COM12... (ttyUSB0, ttyUSB1...) and COM21, COM22... (ttyACM0, ttyACM1...)
ports() {
    local d n found=
    for d in /dev/ttyUSB[0-7] /dev/ttyACM[0-7]; do
        [ -e "$d" ] || continue
        n="${d: -1}"
        case "$d" in *USB*) n=$((11 + n));; *) n=$((21 + n));; esac
        found=1
        if [ -r "$d" ] && [ -w "$d" ]; then echo "COM$n = $d"
        else echo "COM$n = $d   (no permission: run  sudo usermod -aG $(stat -c %G "$d") $USER  then log out and in)"; fi
    done
    [ -n "$found" ] || echo "No USB serial port found. Is the radio connected and switched on?"
}

menu() {
    local apps="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
    mkdir -p "$apps" && cat > "$apps/openlogbook.desktop" <<END
[Desktop Entry]
Type=Application
Name=OpenLogBook
Comment=Amateur radio logbook
Exec="$here/openlogbook.sh"
Icon=$here/openlogbook.png
Categories=HamRadio;Network;
StartupWMClass=openlogbook.exe
END
    echo "OpenLogBook is now in the applications menu. Run this again if you move the folder."
}

case "${1:-}" in
    --ports) ports; exit;;
    --menu) menu; exit;;
    --reset) rm -f "$WINEPREFIX/.openlogbook-setup";;
    -h|--help) sed -n '2,8s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit;;
esac

if [ "$(uname -m)" != x86_64 ]; then say "OpenLogBook needs a 64-bit Intel or AMD computer (this one is $(uname -m))."; exit 1; fi
if [ "$(id -u)" = 0 ]; then say "Please start OpenLogBook as your normal user, without sudo."; exit 1; fi
wine=
for w in wine wine64 /opt/wine-stable/bin/wine /opt/wine-staging/bin/wine /opt/wine-devel/bin/wine /usr/lib/wine/wine64; do
    if command -v "$w" >/dev/null; then wine="$w"; break; fi
done
if [ -z "$wine" ]; then
    say "OpenLogBook needs Wine, which is not installed. Open a terminal and run the line for your Linux:

Ubuntu, Mint, Debian:  sudo apt install wine
Fedora:  sudo dnf install wine
Arch, Manjaro:  sudo pacman -S wine
openSUSE:  sudo zypper install wine

Then start OpenLogBook again."
    exit 1
fi
if [ ! -w "$here" ]; then say "OpenLogBook keeps its log beside itself, and you cannot write to $here. Move the folder to your home folder."; exit 1; fi

if [ "$(cat "$WINEPREFIX/.openlogbook-setup" 2>/dev/null)" != "$setup_version" ]; then
    echo "Preparing Wine for OpenLogBook. This is done once and can take a minute..."
    mkdir -p "$WINEPREFIX"
    if ! "$wine" wineboot -i >/dev/null 2>&1; then say "Wine could not be set up. To see why, run:  WINEPREFIX=\"$WINEPREFIX\" $wine wineboot -i"; exit 1; fi
    have() { command -v fc-list >/dev/null && [ -n "$(fc-list "$1" family 2>/dev/null)" ]; }
    pick() { local f; for f in "$@"; do if have "$f"; then echo "$f"; return; fi; done; echo Tahoma; }
    sans="$(pick 'Segoe UI' 'Open Sans' 'Noto Sans' 'Liberation Sans' 'DejaVu Sans')"
    mono="$(pick Consolas Inconsolata 'Liberation Mono' 'Noto Sans Mono' 'DejaVu Sans Mono')"
    reg="$WINEPREFIX/openlogbook.reg"
    {
        echo 'REGEDIT4'; echo
        echo '[HKEY_CURRENT_USER\Software\Wine\Fonts\Replacements]'
        [ "$sans" = 'Segoe UI' ] || echo "\"Segoe UI\"=\"$sans\""
        [ "$mono" = Consolas ] || echo "\"Consolas\"=\"$mono\""
        echo; echo '[HKEY_LOCAL_MACHINE\Software\Wine\Ports]'
        for n in 0 1 2 3 4 5 6 7; do echo "\"COM$((11 + n))\"=\"/dev/ttyUSB$n\""; echo "\"COM$((21 + n))\"=\"/dev/ttyACM$n\""; done
        # maps and reports open in the Linux web browser
        for k in .html .htm; do echo; echo "[HKEY_CLASSES_ROOT\\$k]"; echo '@="OpenLogBook.web"'; done
        echo; echo '[HKEY_CLASSES_ROOT\OpenLogBook.web\shell\open\command]'; echo '@="C:\\windows\\system32\\winebrowser.exe \"%1\""'
    } > "$reg"
    "$wine" regedit /S "$reg" >/dev/null 2>&1
    "${wine%wine*}wineserver" -k 2>/dev/null || wineserver -k 2>/dev/null   # the ports are read when Wine starts
    echo "$setup_version" > "$WINEPREFIX/.openlogbook-setup"
fi
[ "${1:-}" = --reset ] && shift
cd "$here" && exec "$wine" openlogbook.exe "$@"
