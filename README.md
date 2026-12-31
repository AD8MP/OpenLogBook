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
Winter Field Day, ARRL Field Day, ARRL RTTY Roundup Contest, RAC Winter Contest, North American QSO Party, Weekly RTTY Test, School Club Roundup and 43 state QSO parties are on their own page, [Contest modules](https://github.com/AD8MP/OpenLogBook/releases/tag/contest-modules), one zip each or all the QSO parties in one zip. Copy the .dll files to a folder named `contest` beside `openlogbook.exe`, then use the **Contest** menu.

## Updating
Close OpenLogBook and run the new installer, or replace the program files with the new ones. Your log and settings are in the `data` folder and are not touched.

## Features
OpenLogBook has 24 major functions.

### Logging and your log
1. **Logging contacts**: with New Contact layouts you can design yourself
2. **Callsign lookup**: offline FCC, Canadian and country lists, QRZ.com and HamQTH
3. **The log**: search, edit, bulk changes and undo
4. **Calculator, awards and statistics**
5. **Maps**: your contacts on a world map
6. **Import and export**: ADIF and other formats
7. **QSL cards**: make them, print them or save them as pictures
8. **Online logs**: QRZ Logbook and eQSL.cc, with the eQSL Viewer

### On the air
9. **Rig Control**: shows and sets what your radio allows: Icom, Kenwood, Yaesu, Elecraft and others, flrig and rigctld
10. **Voice Key**: recorded messages over the radio, or your voice from the computer's microphone
11. **CW Keyer**: messages and typed text
12. **CW Decoder**: listens to the radio and shows the text
13. **External Logging**: logs the contacts you make in WSJT-X or JTDX
14. **DX spots**: stations on the air now, and spotting a station yourself
15. **Parks and summits**: POTA, SOTA, WWFF, IOTA and Tiles on the Air
16. **Who hears me**: where your signal is received
17. **Weather, solar and band conditions**
18. **Band plan**
19. **RF exposure**: the evaluation for your station

### Events and teamwork
20. **Contests**: 47 separate modules, 43 of them for state QSO parties
21. **Net Logs**: check-ins with lookups, times and notes, kept for every session
22. **One shared log**: for several computers on a local network

### Keeping it safe and up to date
23. **Backups**: by hand or automatic
24. **Offline data**: updated on a schedule you choose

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
