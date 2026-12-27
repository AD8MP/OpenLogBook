#!/usr/bin/env bash
# Runs as root in a bare Debian, Fedora or Arch container: install Wine as the README says, start the program, take a picture.
set -u
. /etc/os-release; echo "== $PRETTY_NAME"
case "$ID" in
    debian) apt-get update -q >/dev/null; apt-get install -yq wine xvfb imagemagick xdotool procps >/dev/null 2>&1;;
    fedora) dnf install -yq wine xorg-x11-server-Xvfb ImageMagick xdotool procps-ng tar gzip >/dev/null 2>&1;;
    arch) pacman -Syu --noconfirm wine xorg-server-xvfb imagemagick xdotool ttf-liberation >/dev/null 2>&1;;
esac
useradd -m ham; mkdir -p "/t/out"; chmod 777 /t/out; tar -xzf /t/work/OpenLogBook-Linux.tar.gz -C /home/ham; chown -R ham /home/ham
cat > /home/ham/go.sh <<'X'
cd ~; Xvfb :9 -screen 0 1600x1000x24 >/dev/null 2>&1 & sleep 3; export DISPLAY=:9; wine --version 2>/dev/null
./OpenLogBook/openlogbook.sh > ~/log.txt 2>&1 &
for i in $(seq 90); do sleep 2; xdotool search --onlyvisible --name 'Amateur Radio' >/dev/null 2>&1 && break; done; sleep 12
xdotool search --onlyvisible --name . 2>/dev/null | while read -r w; do xdotool getwindowname "$w"; done
import -window root "/t/out/$1.png" 2>/dev/null || magick import -window root "/t/out/$1.png"; 
# past the welcome and the settings, No to the download, then the User's Guide with its first picture
xdotool key Return; sleep 4; xdotool key Escape; sleep 4; xdotool key n; sleep 3; xdotool key F1; sleep 6; import -window root "/t/out/$1-guide.png" 2>/dev/null || magick import -window root "/t/out/$1-guide.png"
tail -5 ~/log.txt; ls OpenLogBook/data; pgrep -a openlogbook | head -2
X
su ham -c "bash /home/ham/go.sh $ID" ; ls /t/out
