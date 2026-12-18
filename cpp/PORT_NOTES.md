# OpenLogBook (formerly HamLog) C++ port – design notes

Source of truth for behaviour: the earlier Python version (not part of this repository).

## Layout
- `src/util.*` strings (UTF-8 everywhere, `u::W`/`u::N` at Win32 boundary), time, paths, JSON.
- `src/sqlite.*` RAII wrapper. `sqlite_min.h` declares the API; links `libsqlite3-0.dll` (import lib made by build.bat)
  unless `third_party/sqlite3.c` + `sqlite3.h` exist, then SQLite is compiled in.
- `src/database.*` (+ generated `fields_gen.cpp`) – log.db / config.db / callbook.db, same schema as Python.
- `src/bands.*` bands, modes, grid/geo. `src/adif.*` ADIF + import mapping. `src/cat.*` (+ `radios_gen.cpp`) CAT.
- `src/net.*` WinHTTP + Winsock. `src/datasources.*` FCC/ISED/cty (zip via Windows tar.exe).
- `src/qrz.*` QRZ XML + Logbook + combined Lookup. `src/backup.*` backups, POTA/SOTA, Leaflet browser maps.
- `src/ui.*` Win32 toolkit: Window base, controls, simple box layout, themes (owner-drawn accent buttons,
  CTLCOLOR brushes), virtual ListView, dialogs, post-to-UI-thread.
- `src/app.*` main window (App). `src/dialogs.cpp` all dialogs. `src/mapview.*` offline GDI+ map.

## Conventions
- A QSO / record is `Row` = `std::map<Str,Str>`; lookup results are Rows with numeric text values.
- Worker threads: `ui::run_bg(work, done, fail)`; results marshalled with `ui::post`.
- Settings keys identical to Python (config.db), so both versions share the data folder.
