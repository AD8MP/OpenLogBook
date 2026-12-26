# OpenLogBook — native Windows (C++ / Win32) build

This is a C++ port of the Python/Tkinter HamLog. It has the same features and uses the same data files, so either version can open the same log.

## Running

`openlogbook.exe` needs only `libsqlite3-0.dll` in the same folder. The icon, world map and map images are built into the exe.

Data lives in `data\` next to the exe: `log.db`, `config.db` and `callbook.db`, with `downloads\` beside them. Set the environment variable `HAMLOG_DATA` to use a different folder, for example a test copy.

## Building

You need MinGW-w64 g++. The build was made with WinLibs UCRT g++ 16.2: `winget install BrechtSanders.WinLibs.POSIX.UCRT`.

```
cpp\build.bat
```

The script:

- Compiles everything in `src\`.
- Embeds `res\openlogbook.rc`: icon, comctl32 v6 / DPI-aware / UTF-8 manifest, version info, and the map data from `assets\` (`worldmap.deflate` is `worldmap.json` packed as raw deflate; a `worldmap.json` beside the exe is read instead if the built-in one is missing). The exe is linked with `-s -Wl,--gc-sections`.
- Links a static exe and writes `..\openlogbook.exe`, plus `..\libsqlite3-0.dll`.

To get one exe with no DLL, put the SQLite amalgamation (`sqlite3.c` and `sqlite3.h` from sqlite.org) in `third_party\`. The script then compiles SQLite into the exe instead.

## Packages and Linux

`python package.py <repository folder> <output folder>` makes both downloads: `OpenLogBook-Windows.zip` and `OpenLogBook-Linux.tar.gz`. They hold the same exe and DLL.

On Linux the exe runs under Wine. `linux/openlogbook.sh` finds Wine, makes a Wine folder for OpenLogBook, names the USB ports (ttyUSB0 = COM11, ttyACM0 = COM21) and picks fonts to stand in for Segoe UI and Consolas. `ui.cpp` shrinks a stand-in that is wider than Consolas.

**Actions > Linux test** on GitHub runs a release on Ubuntu, Debian, Fedora and Arch with a pretend IC-7300MKII (`linux/test`) and keeps pictures of the windows.

Anything new must work under Wine: do not call other Windows programs. `net.cpp` keeps its own time limit under Wine, because Wine can wait forever for a server that connects and then says nothing.

## Source layout

| File | Contents |
|---|---|
| util, sqlite, database, fields_gen | strings/paths/JSON, SQLite wrapper, log + settings DB, QSO field table |
| bands, adif | bands/modes/grids/great-circle maths, ADIF read/write/import/field mapping, POTA/SOTA export |
| unzip | reads the FCC and ISED zip files (stored and deflated); Wine has no tar.exe |
| net, qrz, datasources, backup | WinHTTP (no gzip on file downloads: data.fcc.gov refuses it), QRZ XML lookup + Logbook API, CTY/FCC/ISED offline data with download addresses changeable in Settings > Downloads, backups |
| cat, radios_gen | rig control: Icom CI-V, Kenwood, Yaesu (new + 5-byte), flrig, rigctld; radio table |
| ui | small Win32 toolkit: grid layout, themes, owner-drawn buttons, virtual ListView, background tasks |
| app | main window: entry form, lookup, info panel, log list, menus, rig polling |
| dialogs | QSO editor, Settings (including tab order and carry forward), calculator, ADIF field map, POTA/SOTA export, statistics |
| qsl | QSL card window: highlighted contacts, one card per station (5 contacts a card), name/address from QRZ, picture background, logos from the `Logos` folder beside the exe (bottom left, 0.4/0.55/0.75 in; cached once, copied per draw so threads never share a GDI+ bitmap), save as PNG/JPEG, copy to the clipboard (CF_DIB and PNG), print at 5.5 x 3.5 in |
| spots | DX spotter, in its own window or in the right half of the New contact block (Tools > DX spots): POTA, SOTA, Tiles on the Air and DX cluster spots from the open Spothole API (spothole.app), new spots once a minute while open; a click fills New contact and tunes the rig (FT8/FT4 to the usual dial frequency). A POTA, SOTA or Tiles spot also brings the station's other references of the last hour (`spot_also`, `HAMLOG_SPOT_URL` for tests). A Map button opens the DX spot map (a MapWindow in spot mode): the list's stations coloured by type, placed by spot grid, then log grid, then callbook state, then country (hollow), clicking one does the same as clicking it in the list. OpenLogBook does not contact the SOTA API itself: its terms require approval first |
| clusters | DX cluster list (setting `dx_clusters`, JSON in config.db), a telnet thread per cluster turned on while a spot list is shown, parsing of `DX de` and `sh/dx` lines, and posting a spot (over the open connection if there is one) |
| spotpost | Right-click a contact > Spot this station: posts to POTA (the request pota.app's own site makes) and/or a DX cluster from the list in Settings > Spotting. No direct SOTA or WWFF posting. `HAMLOG_POTA_SPOT_URL` points POTA spots at a test server |
| lan, lan_ui | Network menu: Off / Server / Client. Clients send each SQL statement to the server (TCP port 52740, one JSON line each way; the server gives each client connection its own SQLite connection), get "changed" events, find servers by UDP broadcast on 52741, and keep contacts logged while the server is away in pending.db. Four-digit code, 5 wrong tries = 10 min lockout, private addresses only. `HAMLOG_NET_BIND` limits the server to one address for testing |
| contests | Contest menu: lists the .dll files of the `contest` folder beside the exe, loads one when it is chosen, and answers its requests (settings, log, lookup, map, undo, network). Modules never see passwords or other settings. The interface is `contest/shared/contest_api.h` |
| grids | Tools > Update grids from POTA parks: lists the grids that differ from the (first) park in each contact, and after review and a backup updates them and the distances |
| guide | Help > User's Guide (F1): shows `res\guide.txt`, which is built into the exe. Edit that file when a feature changes. `= Group` lines group the `# topic`s in the topic list |
| mapview | offline map (GDI+): 10 styles, flat (wraps around: one world copy per 360° in view) or azimuthal, gray line, paths, zoom/pan, PNG export; also the live DX spot map |
| qrz (lookups) | QRZ XML and HamQTH XML lookups; `Lookup` runs the ordered, switchable methods in setting `lookup_methods` ("qrz=1,hamqth=0,callbook=1,log=1,cty=1"), each filling only empty fields |
| fillblanks | Edit > Fill blanks: chosen empty fields of many contacts looked up per callsign in the chosen offline and online sources (worker thread), reviewed, then written in one undo step |
| undo | Edit > Undo: before a delete or change the old rows are kept as JSON in config.db table `undo` (per computer, scope "log" or a contest log name, 50 steps, 200k rows) and put back with their ids |
| logtools | Settings > Lookup methods (on/off and order), View > Log columns (which columns and their order), and Edit > Bulk update of contacts (highlighted / shown / all, one field, replace, append or find and replace (wildcards optional), preview, one undo step) |
| wsjtx | WSJT-X / JTDX UDP listener (QDataStream messages: Status fills the Callsign box, QSO Logged / Logged ADIF are looked up and logged once); unicast or multicast |
| propwin | View > Solar flux & band conditions (hamqsl.com solar XML, `HAMLOG_SOLAR_URL` for tests) and View > Band plan (US privileges by class and mode, radio marker, click to tune, spots) |
| timestats | View > Contacts by time of day: hour by band / month / weekday grid and table, filters (also home / portable), change between two periods, click to list, CSV / PNG / print (`HAMLOG_PRINT_PDF` for tests). `paintbox.h` is the painted child window it shares with propwin |
| rfexposure | Tools > RF Exposure: FCC station evaluation with the ARRL calculator's formula (OET 65), 80+ antennas with per-band gains, feed line loss, aerial photo spot picker (Esri World Imagery tiles stitched with GDI+, or USGS NAIP; starts at Settings > Station `station_latlon`, else the grid square: no address lookup), and a small PDF writer for the FCC report with maps (`HAMLOG_NO_OPEN` keeps tests from opening the PDF) |
| cardview | QSL > eQSL Viewer: the pictures in My QSL Cards (`qsl_cards_dir`) as a painted, scrolling thumbnail grid (thumbnails made in the background), callsign/date/band/mode read from file names, card window with print and clipboard, log matching with Mark QSL/eQSL received (undo step), the eQSL.cc inbox download (DownloadInBox.cfm list, GeteQSL.cfm pictures at 4 a minute), and the log upload (ImportADIF.cfm multipart POST, 50 records a batch, a batch with turned-away records resent one by one; `HAMLOG_EQSL_URL` and `HAMLOG_EQSL_GAP_MS` for tests) |
| hears | View > Who hears me: PSKReporter reception reports (one query per 5 min, `HAMLOG_PSK_URL`) and RBN telnet feeds on ports 7000/7001 logged in with the station call while open (`HAMLOG_RBN_HOST`, `HAMLOG_RBN_PORTS`), on a MapWindow in spot mode coloured by band |
| dialogs (awards) | Statistics & awards: DXCC, DXCC band/mode, WAS, WAZ, WPX, VUCC, IOTA, US counties, POTA parks, grids, all from one pass over the log |

## Differences from the Python version

- One native exe with no Python runtime.
- Statistics count continents without regard to case. Imported logs sometimes contain "Eu" as well as "EU".
- The weather line under the clocks comes from Open-Meteo every 15 minutes. It needs your grid square and sends only the position rounded to 0.1 degree.
- QSL cards, the fitted log columns, and the tab order / carry forward pages in Settings are new here.
- A POTA park number sets grid squares (first park if several): Their POTA sets the contact's Grid, My POTA sets MY_GRIDSQUARE and the distance for that contact only. Park locations come from api.pota.app, or from POTA's full list once the grid update has fetched it, and are kept in callbook.db.
- The names of their POTA parks, SOTA summits and WWFF areas are added to Comment ("POTA: Acadia National Park"). SOTA and WWFF names come from Spothole's reference lookup.
- Everything else, including settings keys, the database schema, the backup format and ADIF output, matches the Python version.

## Contest modules (`contest` folder)
One contest = `contest/<Name of the contest>.cpp` (the rules), `.rc` (version, guide) and `.txt` (its topics for Help > User's Guide). `contest\build.bat` makes `contest\<Name>.dll` in the repository folder; the file name is what the Contest menu shows. Each has its own version number, in its `.rc`.

| File in `contest/shared` | What it is |
|---|---|
| contest_api.h | the link with the program: one C function each way, JSON both ways. Only ever added to, with a higher number, so old modules keep working |
| module | the module's side of it in C++ (`host::` settings, log with undo, lookup, map, ADIF export) |
| fieldday | the logging window for class + section contests; a `Rules` struct says what differs. `HAMLOG_WFD_TEST` pretends the event is on now |
| qsoparty | the logging window for state QSO parties (report + county, state, province or DX; multipliers per mode; mobiles and rovers), with a county map; its `QsoPartyRules` say which state |
| michigan_counties.inc, counties/*.inc | outlines of the counties, from the US Census Bureau file cb_2023_us_county_5m (Hawaii: districts, dividing lines approximate) |
| sectmap | ARRL/RAC section map and checklist |

A module with an RCDATA resource named `GROUP` is listed in that submenu of the Contest menu and in that group of the User's Guide (`State QSO Parties`). A state QSO party is a `QsoPartyRules` struct (`shared/qsoparty.h`): bands, points, what counts as a multiplier and how often, powers, categories, bonus functions.

A new contest of another kind writes its own window with `module` and `../../src/ui`, and returns a `ContestModule` from `contest_module()`.
