# OpenLogBook version history

Rules (set Dec 18, 2026): a new feature adds 1 to the middle number and resets the last; a fix or small change adds 1 to the last number. One step per request. Questions, confirmations and rebuild-only requests don't change the version.

| Version | Date | Kind | Change |
|---|---|---|---|
| 1.0.0 | 2026-12-11 | Start | First program: contacts with notes and the standard fields, QRZ lookups, offline callsign data from free sources |
| 1.1.0 | 2026-12-11 | Feature | Offline world map of contacts |
| 1.2.0 | 2026-12-11 | Feature | CI-V control of the IC-7300MKII and other radios |
| 1.3.0 | 2026-12-11 | Feature | Read frequency, mode and power from the radio, 0.5 to 5 second polling |
| 1.3.1 | 2026-12-11 | Fix | Power output was not read from CI-V |
| 1.4.0 | 2026-12-11 | Feature | Set power used for the contact; UTC and local clocks; POTA/SOTA ADIF fields; POTA and SOTA exports |
| 1.5.0 | 2026-12-11 | Feature | Backups to a chosen folder at startup and/or shutdown; clock colors; POTA/SOTA/WWFF boxes side by side |
| 1.6.0 | 2026-12-11 | Feature | ADIF import: choose what to do with OTHER0-9 fields |
| 1.7.0 | 2026-12-11 | Feature | All ACLog ADIF fields stored (not on the New Contact form) |
| 1.8.0 | 2026-12-11 | Feature | 3 decimals for frequency; separate log and settings databases; color schemes |
| 1.9.0 | 2026-12-11 | Feature | Lost radio connection: light red, 3 retries, then bright red |
| 1.9.1 | 2026-12-11 | Small | Logbook icon |
| 1.10.0 | 2026-12-12 | Feature | Click Time On for the current time; user-defined tab order |
| 1.11.0 | 2026-12-12 | Feature | Click Time Off for the current time; carry forward chosen fields |
| 1.12.0 | 2026-12-12 | Feature | Rewritten in C++ (native Windows program) |
| 1.13.0 | 2026-12-12 | Feature | Splash screen; Time On filled after the callsign; color scheme background fix; Log QSO button color |
| 1.13.1 | 2026-12-12 | Fix | Band and Mode highlighted too early; full-screen layout of Station Information |
| 1.14.0 | 2026-12-12 | Feature | QSL card window; log columns fill the window; callsign always in capitals; menu tidy-up |
| 1.15.0 | 2026-12-12 | Feature | QSL card: RST, QRZ name and address, background fader, station address, rig and antenna |
| 1.16.0 | 2026-12-12 | Feature | QSL Save all; temperature and wind under the clocks |
| 1.17.0 | 2026-12-12 | Feature | DX spotter window (POTA, SOTA, Tiles, DX clusters), click to fill New Contact and tune |
| 1.18.0 | 2026-12-12 | Feature | Park grids from POTA references; spotter docked or in its own window |
| 1.19.0 | 2026-12-12 | Feature | Update grids from POTA parks (with checking first); DX spots menu |
| 1.20.0 | 2026-12-13 | Feature | About text and user guide |
| 1.20.1 | 2026-12-13 | Small | Renamed OpenHamLog |
| 1.20.2 | 2026-12-13 | Small | Renamed OpenLogBook (openlogbook.exe) |
| 1.20.3 | 2026-12-13 | Small | Project folder renamed to openlogbook |
| 1.21.0 | 2026-12-13 | Feature | Whole log shown, with a log list limit setting |
| 1.22.0 | 2026-12-13 | Feature | Spot a contact from the log (right-click); Spotting settings |
| 1.23.0 | 2026-12-13 | Feature | Network server/client with a 4-digit code |
| 1.24.0 | 2026-12-14 | Feature | Winter Field Day window |
| 1.25.0 | 2026-12-14 | Feature | Edit in the WFD log; maps for all, selected, by initials |
| 1.25.1 | 2026-12-14 | Fix | Class and section no longer filled from last year's log |
| 1.26.0 | 2026-12-14 | Feature | Operator initials fill the Op box in both logs |
| 1.27.0 | 2026-12-14 | Feature | WFD: ARRL section map colored as worked, band and Op filters, new layout |
| 1.27.1 | 2026-12-14 | Fix | WFD map background color; world map buttons moved |
| 1.27.2 | 2026-12-14 | Small | WFD log shorter so the buttons fit; minimum window size |
| 1.27.3 | 2026-12-14 | Small | WFD buttons moved into menus; windows fit the screen |
| 1.28.0 | 2026-12-14 | Feature | View > Small screen (1366 x 768) |
| 1.29.0 | 2026-12-14 | Feature | "Backup In Progress!" window |
| 1.29.1 | 2026-12-16 | Small | WFD shows the station's name |
| 1.30.0 | 2026-12-16 | Feature | WFD duplicate warning (red Callsign box) |
| 1.31.0 | 2026-12-16 | Feature | List of DX clusters to turn on/off, add and delete |
| 1.32.0 | 2026-12-17 | Feature | World map of DX spots |
| 1.33.0 | 2026-12-17 | Feature | Maps wrap around east-west; code cleanup |
| 1.34.0 | 2026-12-17 | Feature | Maps scroll north-south; zoom to home and spot on click |
| 1.34.1 | 2026-12-17 | Small | Map follows the spot list; map snaps back at the poles |
| 1.34.2 | 2026-12-18 | Small | User guide reorganized |
| 1.35.0 | 2026-12-18 | Feature | WSJT-X/JTDX link, ARRL Field Day, more awards, solar window, band plan, HamQTH, lookup methods, weekly FCC update, undo, who hears me map, bulk update |
| 1.36.0 | 2026-12-18 | Feature | Bulk update: find and replace |
| 1.36.1 | 2026-12-18 | Small | Empty Find fills blank fields; Spotting Find box and Map button moved |
| 1.37.0 | 2026-12-18 | Feature | Settings menu; View > Log columns with sideways scrolling; color scheme and log limit in View; download addresses in Settings; FCC download fixed |
| 1.38.0 | 2026-12-18 | Feature | Previous QSOs: recent dups in red (hours, same band, same mode under Settings > Station > Dups) |
| 1.39.0 | 2026-12-18 | Feature | Bulk update: Dates from / to; Dups settings moved to their own Settings page next to Downloads |
| 1.39.1 | 2026-12-18 | Small | Sorting by date goes by date and time; map paths start at each contact's My Grid |
| 1.40.0 | 2026-12-18 | Feature | View > Contacts by time of day: hours by band or month, filters, UTC or local time, click to list, CSV, picture and print |
| 1.41.0 | 2026-12-18 | Feature | Several callsigns at once, separated by commas; Contacts by time of day: weekdays, home / portable, comparing two periods |
| 1.41.1 | 2026-12-18 | Small | While the WSJT-X / JTDX link is on, the radio is left to that program: no connection, no Rig Lost |
| 1.42.0 | 2026-12-18 | Feature | All offline lists (countries, Canada, USA, POTA parks) updated every Monday; POTA park list added to the Data menu and Update ALL |
| 1.43.0 | 2026-12-19 | Feature | Edit > Fill blanks from the databases (chosen fields, contacts and sources, with review); S meter red to S4, yellow S5 to S7, green from S8 |
| 1.44.0 | 2026-12-20 | Feature | Linux download (runs under Wine) with a start script; the FCC and Canada lists are unpacked by the program itself |
| 1.45.0 | 2026-12-20 | Feature | Clicking a POTA, SOTA or Tiles spot also fills in what the same station is spotted for in the other two |
| 1.46.0 | 2026-12-20 | Feature | % (any text) and ? (one character) in every search box |
| 1.47.0 | 2026-12-20 | Feature | Smaller program (15.6 to about 10.5 MB), Undo takes far less room, faster new-country check |
| 1.48.0 | 2026-12-20 | Feature | Several callsigns: Station Information shows each one's full details, and scrolls |
| 1.49.0 | 2026-12-20 | Feature | Callsign, State/Prov, Mode, exchanges, Op, POTA, SOTA and IOTA boxes type in capitals only |
| 1.49.1 | 2026-12-20 | Fix | Their and My WWFF boxes also type in capitals only |
| 1.50.0 | 2026-12-21 | Feature | Tools > RF Exposure: station evaluation like the ARRL calculator, 80+ antennas, FCC report PDF with formulas and aerial-photo maps |
| 1.51.0 | 2026-12-21 | Feature | RF Exposure: Rybakov antennas, Esri World Imagery photos worldwide (USGS still a choice), worldwide address lookup |
| 1.52.0 | 2026-12-21 | Feature | RF Exposure: T2LT antennas 20m-70cm; station Latitude, longitude in Settings > Station replaces the online address lookup (grid square if empty) |
| 1.53.0 | 2026-12-21 | Feature | QSL card: Copy image to the clipboard; logos from the Logos folder side by side in the bottom left corner, three sizes |
| 1.54.0 | 2026-12-21 | Feature | Clicking a spot puts every station spotted on the same frequency at the same park, summit, tile or WWFF area in Callsign, separated by commas; WWFF area from the spot fills Their WWFF |
| 1.55.0 | 2026-12-21 | Feature | eQSL Viewer: My QSL Cards as a scrolling grid in four sizes, find, card window (previous/next, zoom, copy, print), linked to the log with Mark QSL / eQSL received, download from the eQSL.cc inbox; new QSL and Map menus, View > Reports, File > Backup; spot list shows each callsign once (newest) |
| 1.56.0 | 2026-12-21 | Feature | QSL cards: thank-you line for contacts at a park, summit, WWFF area or tile (and for contacts with you while activating), with a tick box; QSL > Create QSL Cards |
| 1.57.0 | 2026-12-21 | Feature | Upload contacts to eQSL.cc (selected, or all not yet uploaded; marked eQSL sent; optional QTH nickname); the QRZ menu is now Online Logs |
| 1.57.1 | 2026-12-21 | Fix | Guide: a QSL card background picture should be 11 wide by 7 tall |
| 1.57.2 | 2026-12-21 | Fix | Guide: clearer wording for the QSL card background picture (11:7 ratio) |
| 1.58.0 | 2026-12-22 | Feature | QSL card: drag the logos on the card to change their order; guide lists the logo sizes in pixels |
| 1.58.1 | 2026-12-22 | Fix | Guide: card and logo pixel sizes are under Save image and Copy image |
| 1.59.0 | 2026-12-22 | Feature | Edit QSO window: POTA, SOTA, WWFF, IOTA and SIG references, theirs and mine, are on one tab |
| 1.60.0 | 2026-12-22 | Feature | Edit QSO window: the references tab is called Programs, the AC Log tab is called Other, and Initials is on My Station |
| 1.61.0 | 2026-12-22 | Feature | SIG and SIG Info (theirs and mine) stay matched to the POTA park when it is changed, cleared, bulk edited or imported |
| 1.62.0 | 2026-12-22 | Feature | A park is kept in one field (POTA Ref / My POTA Ref). SIG and SIG Info are no longer stored; they are written on export and upload |
| 1.63.0 | 2026-12-22 | Feature | POTA exports and counts: a contact with a station in several parks is one entry for each of their parks |
| 1.64.0 | 2026-12-22 | Feature | Data menu: choose how often all offline data is updated (never, daily, weekly, every 2 weeks, monthly) and on which day |
| 1.65.0 | 2026-12-23 | Feature | Contests are separate modules in the contest folder, listed in the Contest menu: Winter Field Day 1.0.0 and ARRL Field Day 1.0.0, downloaded separately |
| 1.66.0 | 2026-12-23 | Feature | Weather under the clocks also shows what the wind is gusting up to, with the wind on its own line |
| 1.67.0 | 2026-12-23 | Feature | Contest > State QSO Parties: a module for each of 42 more state and regional QSO parties (1.0.0 each), with Michigan (1.1.0) moved there; their help is a group of its own in the user guide |
| 1.68.0 | 2026-12-23 | Feature | User guide: the groups of topics on the left open and close, and are closed at first |
| 1.69.0 | 2026-12-23 | Feature | Contest > Contest calendar: a list of the next 12 months of the installed contests, made when asked for; new contacts start with QSL Sent and Rcvd at N; the weather is on one line where it fits. New contest modules: RAC Winter Contest 1.0.0 and North American QSO Party 1.0.0; the other modules (1.1.0, Michigan 1.2.0) give their dates to the calendar. The Windows download is also an installer |
| 1.70.0 | 2026-12-24 | Feature | File > Export WWFF activation logs and Export Tiles on the Air activation logs (highlighted contacts, or a date and time range); Data > Fill in My WWFF from POTA parks |
| 1.70.1 | 2026-12-24 | Fix | Main window: no pieces of old labels left on the screen when the weather takes a second line (Linux) or the window is resized, and the clocks keep their time in a narrow window |
| 1.71.0 | 2026-12-25 | Feature | Settings > WSJT-X: check POTA, SOTA, WWFF and Tiles spots for the station picked in WSJT-X, fill in its references and add the spot to Notes (off at first) |
| 1.72.0 | 2026-12-25 | Feature | Rig Control button: a window that shows and changes everything the connected radio allows: frequency, modes, meters, levels, scope with waterfall, transmit with safeguards, radio settings, memories and typed commands. Closed while the WSJT-X link is on |
| 1.72.1 | 2026-12-25 | Fix | Rig Control: the program no longer closes when the radio's USB connection drops; it says so and connects again. Fewer questions a second to the radio |
| 1.73.0 | 2026-12-25 | Feature | Rig Control > Settings files: save everything the radio lets the computer set, with its memories, to a file, and load it back after a list of what differs. The settings from before are saved first. User guide: how to record the voice keyer |
| 1.74.0 | 2026-12-25 | Feature | Voice Key, next to Rig Control: record up to ten messages of two minutes with a microphone of the computer and play them over the radio, once or again and again with 3, 5 or 10 seconds between |
| 1.75.0 | 2026-12-25 | Feature | Voice Key: F1 to F10 send the messages and Ctrl+F1 to Ctrl+F10 play them on the computer, F12 switches Repeat; while the window is open the usual F keys need Shift. Recording level and an analog level meter |
| 1.75.1 | 2026-12-25 | Fix | Linux: the map no longer stops the program on Ubuntu 22.04 when the sun is far outside the picture; zooming is faster. Guide: which windows can make the radio transmit |
| 1.76.0 | 2026-12-25 | Feature | Voice Key: the meter works only while something is recorded or played, silence is cut off new recordings, and all messages play equally loud |
| 1.77.0 | 2026-12-25 | Feature | Rig Control: drawing the scope takes the computer about 40% less work. Scope menu: speed (automatic, full, medium, slow) and waterfall on or off, for slower computers |
| 1.78.0 | 2026-12-26 | Feature | CW Keyer: ten messages with fill-in words and typed text, standard or Farnsworth spacing, practice on the computer. CW Decoder: reads one signal from the radio's sound, shows the tones, and warns when the computer is too slow. Voice Key: hold F11 to talk through the computer's microphone, VOX by OpenLogBook or the radio, AM and FM, and radios without data modes. User guide: Radio setup tab for the radio in the settings |
| 1.79.0 | 2026-12-26 | Feature | Voice Key: silence at the beginning and at the end of a message can be removed separately. It asks after each recording instead of always cutting both, and the Recordings menu does it for any message |
| 1.80.0 | 2026-12-26 | Feature | View > Height of the log list: how much of the window the log takes, 30% unless you choose another. The log gives way when the window is too low, so the status line stays visible |
| 1.80.1 | 2026-12-26 | Fix | With View > Small screen, the callsign text fits its box and is no longer cut off at the bottom |
| 1.81.0 | 2026-12-26 | Feature | CW Decode button next to CW Keyer. View > Advanced shows or hides the Rig Control, Voice Key, CW Keyer and CW Decode buttons. The eQSL Viewer is in the QSL menu only, and the CW items are no longer in the Tools menu |
| 1.81.1 | 2026-12-26 | Fix | New logo: a globe with AD8MP in place of the diamond. The notices of the parts made by others are in every download and Help > About |
| 1.81.2 | 2026-12-26 | Small | The User guide is called User's Guide, and its Radio setup tab is gone |
| 1.83.0 | 2026-12-27 | Feature | Search log finds a date or a range of dates (20261201-20261231), in UTC or, with l at the end, in local time. View > Date pattern (YMD, MDY, DMY) and View > Frequency (MHz or kHz, 1 to 3 decimal places) set how dates and frequencies are shown and typed everywhere |
| 1.84.0 | 2026-12-27 | Feature | Frequencies in megahertz are shown as 14.074.000, with 1 to 6 decimal places. All Contest / ARRL fields can be log columns. With a serial number column shown, New Contact has a Serial Rcvd box, and Serial sent beside Also send to QRZ numbers each new contact |
| 1.84.1 | 2026-12-27 | Change | New Contact always shows Contest, Exch Sent, Exch Rcvd, Serial Sent and Serial Rcvd. Also send to QRZ is beside QSL card, above the log |
| 1.84.2 | 2026-12-27 | Change | DUPE above the callsign shows the hours since the last contact and the band |
| 1.84.3 | 2026-12-27 | Fix | Notes (private) are no longer sent to the QRZ Logbook |
| 1.85.0 | 2026-12-27 | Feature | Help > Start Up Guide: a short guide with pictures, step by step, for first-time users |
| 1.85.1 | 2026-12-27 | Change | The Start Up Guide and the User's Guide are one guide: first steps with pictures at the front, messages and a glossary at the end |
| 1.86.0 | 2026-12-27 | Feature | Maps: a Center button shows all contacts and your station with 10% free at each edge, and contact maps open that way |
| 1.87.0 | 2026-12-28 | Feature | View > New Contact layout: turn boxes off and on, move them and change their width in a window of its own, with any field of the log. Layouts are saved by name, each for New Contact alone and beside the DX spots, and the default can always be chosen again |
| 1.88.0 | 2026-12-28 | Feature | The weather has relative humidity, and is always in two rows: temperature, humidity and clouds, then the wind and its gusts. The DX spots beside New Contact start one row lower |
| 1.88.1 | 2026-12-28 | Change | In a maximized window the weather is to the right of the clocks. The output power meter is off the main window, and Peak this QSO is next to SWR |
| 1.88.2 | 2026-12-28 | Change | Help > Contact the Creator: a word from the author, and where to write about a radio that gives trouble |
| 1.89.0 | 2026-12-28 | Feature | Voice Key: the Digital box next to Pause chooses whether the radio changes from USB to USB-D, or LSB to LSB-D, while it transmits |
| 1.90.0 | 2026-12-28 | Feature | Rig Control has the bands, modes and choices of the radio chosen in Settings, and opens again when another one is chosen. The radios in Settings are in alphabetical order by make, then model |
| 1.90.1 | 2026-12-28 | Fix | On Linux, Rig Control shows the digits of the frequency |
| 1.91.0 | 2026-12-28 | Feature | Xiegu G90: changes to U-D and L-D with the G90's own command (firmware 1.80 or newer), and Voice Key transmits only after the radio confirms the change |
| 1.92.0 | 2026-12-28 | Feature | Settings > Station: From GPS fills in the latitude, longitude and grid square from a GPS receiver |
| 1.93.0 | 2026-12-28 | Feature | File > Open for another log; a dark version of every color scheme; DX spots, reports, solar data, band plan, Who hears me and Advanced moved from View to Tools; Settings: QRZ / HamQTH is now Online Data, Tab order lists all fields, Carry forward lists only fields that lookups do not fill |
| 1.93.1 | 2026-12-28 | Fix | Linux: dark lists and drop-down boxes; messages that still named Settings > QRZ say Online Data |
| 1.93.2 | 2026-12-28 | Fix | Closing OpenLogBook while DX spots were being fetched could leave it running, using more and more memory |
| 1.94.0 | 2026-12-29 | Feature | A callsign with a country prefix, such as J6/W1ABC: W1ABC is looked up for the name and address when the whole callsign has no page, the country and zones come from the prefix, and the grid is the middle of the country |
| 1.94.1 | 2026-12-29 | Fix | /P (portable) and /M (mobile) after a callsign are left out when it is looked up |
| 1.95.0 | 2026-12-29 | Feature | Tools > Net Logs: a window for the stations checking in to a net, with lookups, check-in and check-out times and notes. The sessions are kept in NetLogs.db, can be opened again, and are in every backup |
| 1.96.0 | 2026-12-29 | Feature | Net Logs: Freq and Mode of the net, a Traffic check box and column (Y, N or the number of messages), and notes twice as high |
| 1.97.0 | 2026-12-29 | Feature | Net Logs: weather and solar conditions at the start of the net, a text for Winlink, and saving as PDF |
| 1.97.1 | 2026-12-29 | Change | Net Logs: weather and solar conditions are lines in the session heading, collected when the window opens; in the heading of the text and the PDF too |
| 1.97.2 | 2026-12-29 | Change | Net Logs: the weather and solar conditions of the main program are shown below Name of Net, and Stations > Reread weather and solar reads them again |
| 1.98.0 | 2026-12-29 | Feature | Net Logs: File > Delete session deletes the session shown, several can be deleted at once in Open session, and File > Lock session protects a session from changes |
| 1.99.0 | 2026-12-29 | Feature | Voice Key: an equalizer with seven bands for the sound to the radio and for Listen on. QRZ Logbook: uploading a contact again is removed, a contact is sent only once |
| 1.99.1 | 2026-12-29 | Fix | Voice Key: F11 no longer waits for the microphone to wake up after a message or a pause |
| 1.99.2 | 2026-12-29 | Change | Voice Key: a clearer window, with lines between its parts, the equalizer below Listen on, and F11 shown as PTT |
| 1.100.0 | 2026-12-29 | Feature | Voice Key: Volume to Speaker sets how loud a message is heard on this computer; shorter names for the sound outputs |
| 2.1.0 | 2026-12-29 | Change | New version number after 1.100.0. The User's Guide has a list of the major functions |
| 2.1.1 | 2026-12-29 | Change | Voice Key: To Speaker and Volume to Speaker are as wide as To Radio, and the dB meter is higher |
| 2.1.2 | 2026-12-29 | Change | Voice Key: a Compression dial, Off to 15 dB, for the messages, F11 and VOX; the window stays in front of the main window |
| 2.1.3 | 2026-12-29 | Change | Voice Key: the equalizer has dials instead of sliders, turned like the Compression dial |
| 2.1.4 | 2026-12-29 | Change | User's Guide: new topic "Sounding good on the air" with pictures of Voice Key and suggested settings |
| 2.1.5 | 2026-12-29 | Change | Voice Key: three sound presets for SSB and a User Defined one (Set, Recall) in the Microphone menu |
| 2.1.6 | 2026-12-29 | Change | Spot this station: F3 spots the last contact, and the note is filled in with the reports, thanks and references |
| 2.1.7 | 2026-12-29 | Change | Spot this station: a single reference is added to the note as well |
| 2.1.8 | 2026-12-29 | Change | Spot this station: a shorter note, S 59 / R 57, TNX 73 |
| 2.1.9 | 2026-12-29 | Change | Net Logs: Offset and PL Tone for FM; room for nets of a thousand stations and more |
| 2.1.10 | 2026-12-30 | Change | Net Logs: Offset and PL Tone appear as soon as FM is typed or chosen |
| 2.1.11 | 2026-12-30 | Change | DX spots: a check box takes the mode from the US band plan when the spotter named none |
| 2.1.12 | 2026-12-30 | Change | The WSJT-X / JTDX link is now called External Logging; the lamp says External |
| 2.1.13 | 2026-12-31 | Fix | Contacts from External Logging keep the full frequency the other program sent, down to 1 Hz. Before, it was rounded to the decimal places that View > Frequency shows, 3 at first. A contact that is sent again and is in the log with a rounded frequency gets its missing digits |
