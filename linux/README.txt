OpenLogBook 1.82.1 - amateur radio logbook, for Linux (64-bit Intel or AMD)

This is the Windows program, run by Wine, a free add-on that runs Windows programs
on Linux. Wine gets a folder of its own for OpenLogBook and touches nothing else.

TO RUN
1. Install Wine once. In a terminal:
     Ubuntu, Mint, Debian:  sudo apt install wine
     Fedora:                sudo dnf install wine
     Arch, Manjaro:         sudo pacman -S wine
     openSUSE:              sudo zypper install wine
2. Keep these files together in a folder of your own, such as ~/OpenLogBook.
   The program keeps its log beside itself, in the data folder.
3. In a terminal in that folder:  ./openlogbook.sh
   The first start takes up to a minute. A message that "wine32 is missing" can be ignored.
4. Enter your callsign and grid square in Settings.
5. Choose Data > Update ALL offline data to download the free callsign lists
   (the USA list is about 190 MB).

To put OpenLogBook in your applications menu:  ./openlogbook.sh --menu
Press F1 in the program for the user guide.

CONNECTING A RADIO BY USB
Your radio's USB port has a COM number in Settings > Rig control:
     /dev/ttyUSB0 is COM11, ttyUSB1 is COM12, and so on
     /dev/ttyACM0 is COM21, ttyACM1 is COM22, and so on
     ./openlogbook.sh --ports  lists the ones connected now
The first time, Linux may not let you use the port. Run this, then log out and in:
     sudo usermod -aG dialout $USER        (Arch: uucp instead of dialout)
You can also use flrig or rigctld running on the same computer.

IF SOMETHING IS WRONG
     ./openlogbook.sh --reset  sets up the Wine folder again. Your log is not touched.
The Wine folder is ~/.local/share/openlogbook/wine

TO UPDATE
Close OpenLogBook and unpack the new version over the old one. Your log and settings
are in the data folder, which stays as it is. The same data folder works on Windows.

The data folder also holds your QRZ and other passwords as plain text. Don't share it.

CONTESTS
Winter Field Day, ARRL Field Day and other contests are separate downloads.
Contest > Get contest modules opens the page. Copy the .dll file from the
download to the folder "contest" beside openlogbook.exe.

RADIO HELP
Help > User guide can have a tab for your radio, with drawings and the maker's
manuals. The help for each radio is a separate download: "Get radio help" in
the guide opens the page. Extract it in the folder "help" beside
openlogbook.exe.

Source code and new versions: https://github.com/AD8MP/OpenLogBook
License: GNU General Public License v3.0, see LICENSE.txt
Parts made by others: see THIRD-PARTY-NOTICES.txt
