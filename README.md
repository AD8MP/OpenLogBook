# OpenLogBook

OpenLogBook is a free amateur radio logbook for Windows and Linux. It looks up each callsign as you type, reads the frequency and mode from your radio, and keeps your log on your own computer.

## Download and run on Windows

You need 64-bit Windows 10 or 11. There is nothing to install.

1. Open the [latest release](https://github.com/AD8MP/OpenLogBook/releases/latest) and download **OpenLogBook-Windows.zip**.
2. Unzip it into a folder of your own, such as `Documents\OpenLogBook`. Don't use `Program Files`: the program keeps its log beside itself.
3. Run `openlogbook.exe`. Keep `libsqlite3-0.dll` in the same folder.
4. Enter your callsign and grid square in **Settings**, then choose **Data > Update ALL offline data** to download the free callsign lists.

The program is not signed, so Windows may show "Windows protected your PC" the first time. Choose **More info > Run anyway** if you trust the download.

Press **F1** in the program for the full user guide.

## Download and run on Linux

You need a 64-bit Intel or AMD computer and [Wine](https://www.winehq.org), a free add-on that runs Windows programs on Linux.

1. Install Wine once. On Ubuntu, Mint or Debian: `sudo apt install wine`. On Fedora: `sudo dnf install wine`. On Arch: `sudo pacman -S wine`.
2. Open the [latest release](https://github.com/AD8MP/OpenLogBook/releases/latest) and download **OpenLogBook-Linux.tar.gz**.
3. Unpack it in your home folder: `tar -xzf OpenLogBook-Linux.tar.gz`
4. Run `./openlogbook.sh` in the new `OpenLogBook` folder. The first start takes up to a minute.
5. Enter your callsign and grid square in **Settings**, then choose **Data > Update ALL offline data**.

To add it to your applications menu, run `./openlogbook.sh --menu`. A radio on USB port ttyUSB0 is **COM11** in the program; `README.txt` has the details.

It has been tested on Ubuntu 22.04 and 24.04 with a simulated radio, and starts on Debian 12 and 13, Fedora and Arch. Reports from real radios on Linux are welcome under **Issues**.

## Updating

Close OpenLogBook and replace `openlogbook.exe` and `libsqlite3-0.dll` with the new ones (on Linux, also `openlogbook.sh`). Your log and settings are in the `data` folder and are not touched.

## What it does

- Callsign lookups from offline FCC, Canadian and country lists (updated every Monday), and from QRZ.com or HamQTH if you have an account
- Radio control over USB or serial (Icom, Kenwood, Yaesu), or through flrig or rigctld
- DX spots from POTA, SOTA, Tiles on the Air and DX clusters, in a list and on a map
- POTA, SOTA and WWFF references, with park grids and activation log export
- Logging from WSJT-X and JTDX
- Contest modules, downloaded separately: Winter Field Day and ARRL Field Day, with dupe checks and section map
- Built-in world map with paths and gray line
- Fill the blanks in an old log from the offline and online databases, and change many contacts at once
- Awards, statistics, and contacts by time of day
- QSL cards, ADIF import and export, QRZ Logbook upload, automatic backups
- One log shared by several computers on a local network

## Change the program

The source is C++17 for the plain Windows API. Get it with **Code > Download ZIP** above, or:

```
git clone https://github.com/AD8MP/OpenLogBook.git
```

1. Install the MinGW-w64 compiler: `winget install BrechtSanders.WinLibs.POSIX.UCRT`
2. Run `cpp\build.bat`.

It writes `openlogbook.exe` and `libsqlite3-0.dll` to the top folder. Linux uses the same two files.

| Folder or file | What it holds |
|---|---|
| `cpp\src` | The program's source code |
| `cpp\res` | Version details, and `guide.txt`, the text of the user guide |
| `linux` | The Linux start script, its README, and the Linux test |
| `cpp\assets`, `icons` | Icon, splash picture and maps built into the program |
| [`cpp\README.md`](cpp/README.md) | What each source file does, and notes for building and testing |
| [`Version history.md`](Version%20history.md) | What changed in each version |

## Your data and privacy

Your log stays in the `data` folder on your computer. Passwords for QRZ, HamQTH and DX clusters are kept there as plain text, so don't share that folder. The user guide lists everything the program sends over the internet.

## License

GNU General Public License v3.0. See [LICENSE](LICENSE). Copyright (C) 2026 AD8MP.

Map data: Natural Earth (public domain) and NASA imagery. The online map uses OpenStreetMap and Leaflet. The database is [SQLite](https://sqlite.org) (public domain).

Created by AD8MP with assistance from Claude.
