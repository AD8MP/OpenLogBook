# OpenLogBook

A free amateur radio logbook for Windows and Linux. It looks up callsigns as you type, reads your radio, and keeps your log on your own computer.

**[Download OpenLogBook](https://github.com/AD8MP/OpenLogBook/releases/latest)** · **[Download contest modules](https://github.com/AD8MP/OpenLogBook/releases/tag/contest-modules)**

## Windows (10 or 11, 64-bit)
1. Run **OpenLogBook-Setup-x.y.z.exe**. If Windows warns about an unknown program, choose **More info > Run anyway** if you trust the download. It needs no administrator password.
2. Start OpenLogBook from the Start menu or the desktop.
3. Enter your callsign and grid square in **Settings**, then choose **Data > Update ALL offline data**.

**OpenLogBook-Setup-x.y.z.zip** holds the same installer and **Start Here.htm**, the first steps with pictures, to read in your web browser.

Without installing: unzip **OpenLogBook-Windows.zip** into a folder of your own, not `Program Files`, and run `openlogbook.exe`.

Press **F1** for the User's Guide.

## Linux (64-bit Intel or AMD)
1. Install [Wine](https://www.winehq.org), for example `sudo apt install wine`.
2. `tar -xzf OpenLogBook-Linux.tar.gz`, then run `./openlogbook.sh` in the new folder. See `README.txt` there for radios and the applications menu.

## Contests
Winter Field Day, ARRL Field Day, RAC Winter Contest, North American QSO Party and 43 state QSO parties are on their own page, [Contest modules](https://github.com/AD8MP/OpenLogBook/releases/tag/contest-modules), one zip each or all the QSO parties in one zip. Copy the .dll files to a folder named `contest` beside `openlogbook.exe`, then use the **Contest** menu.

## Updating
Close OpenLogBook and run the new installer, or replace the program files with the new ones. Your log and settings are in the `data` folder and are not touched.

## Features
- Callsign lookup: offline FCC, Canadian and country lists, QRZ.com, HamQTH
- Radio control: Icom, Kenwood, Yaesu, Elecraft and others, flrig, rigctld; the Rig Control window shows and sets all the radio allows; Voice Key plays recorded messages over the radio, or your voice from the computer's microphone
- CW: a keyer with messages, typed text and Farnsworth spacing, and a decoder that listens to the radio
- DX spots, POTA, SOTA, WWFF and Tiles on the Air, WSJT-X and JTDX
- Maps, awards, statistics, QSL cards, eQSL.cc and QRZ Logbook
- Net logs: check-ins with lookups, times and notes, kept for every session
- ADIF import and export, automatic backups, one log shared on a local network

## Building
Install MinGW-w64 (`winget install BrechtSanders.WinLibs.POSIX.UCRT`), run `cpp\build.bat`, then `cpp\contest\build.bat` for the contests and `cpp\installer\build.bat` for the installer. [Notes on the source](cpp/README.md) · [Version history](Version%20history.md)

## Contact the Creator
Thank you for trying OpenLogBook. This program was created out of a desire to have a logging program that fit the way I logged my contacts and used that information, and as a way of furthering my enjoyment of the hobby.

I have not tested this program on all the radios available on the market, so if you are having issues with your specific radio please reach out to me at dmpete316 at gmail dot com.

73  
David Peterson AD8MP

## Privacy and license
Passwords are kept as plain text in the `data` folder, so don't share it.

GPL v3.0, see [LICENSE](LICENSE); parts made by others: [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES.txt). Copyright (C) 2026 AD8MP. Map data: Natural Earth and NASA; online map: OpenStreetMap and Leaflet; database: SQLite. Radio command data for Rig Control: Icom's CI-V reference guide, [wfview](https://wfview.org) (GPL v3) and [Hamlib](https://hamlib.github.io). Created by AD8MP with assistance from Claude.
