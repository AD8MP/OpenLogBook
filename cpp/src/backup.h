// Backups of the log (and config) to a user-chosen folder; POTA / SOTA export formats; browser (Leaflet) maps.
#pragma once
#include "database.h"

struct BackupError : std::runtime_error { using std::runtime_error::runtime_error; };
StrVec make_backup(LogDB& logdb, const Str& folder, const Str& reason = "manual", int keep = 20,
                   bool with_adif = true, const Str& station_call = "");
StrVec list_backups(const Str& folder);   // newest first
void prune_backups(const Str& folder, int keep);
Str net_logs_path();                                      // data\NetLogs.db (netlog.cpp has the window)
Str backup_net_logs(const Str& base);                     // base + ".netlogs"; "" if there are no net logs
void prune_net_logs(const Str& folder, int keep);
Str restore_net_logs(Db& to, const Str& backup_path);     // returns the safety copy path
Str restore_backup(LogDB& logdb, const Str& backup_path);   // returns the safety copy path

// ---------- POTA / SOTA ----------
StrVec refs(const Str& text);
StrVec validate_refs(const Row& q);
struct ActKey { Str park, date; bool operator<(const ActKey& o) const { return date != o.date ? date < o.date : park < o.park; } };
std::vector<Row> split_parks(const Row& q);   // one copy of the contact for each of their parks (POTA credits a park per entry)
std::map<ActKey, std::vector<Row>> pota_activations(const std::vector<Row>& qsos);   // already split
int pota_contacts(const std::vector<Row>& activation);   // towards the 10: each station once per band, mode and park of theirs
Str pota_filename(const Str& station_call, const Str& park, const Str& date);
int write_pota_file(const Str& path, const Str& station_call, const Str& park, const std::vector<Row>& qsos);
std::vector<std::pair<Str, int>> export_pota(const Str& folder, const Str& station_call,
                                             const std::map<ActKey, std::vector<Row>>& acts, const std::vector<ActKey>& keys);
// WWFF and Tiles on the Air: one file for each area or tile, UTC day and station callsign
struct Activation { Str ref, date, call; std::vector<Row> qsos; };
std::vector<Activation> wwff_activations(const std::vector<Row>& qsos, const Str& station_call);
// tile: used in place of My Grid when given. no_tile counts the contacts left out for want of a 6-character grid.
std::vector<Activation> tiles_activations(const std::vector<Row>& qsos, const Str& station_call, const Str& tile, int& no_tile);
Str tile_of(const Str& grid);   // "EN82nm55" -> "EN82NM"; "" if it is not a 6-character grid
Str write_wwff(const Str& folder, const Activation& a);    // the path written
Str write_tiles(const Str& folder, const Activation& a);
int write_pota_hunter(const Str& path, const Str& station_call, const std::vector<Row>& qsos);
std::vector<Row> sota_select(const std::vector<Row>& qsos, const Str& role);   // activator / chaser / all
int write_sota_adif(const Str& path, const Str& station_call, const std::vector<Row>& qsos);
int write_sota_csv(const Str& path, const Str& station_call, const std::vector<Row>& qsos);

// ---------- browser maps (needs internet for tiles) ----------
Str show_contact_web(const Row& info, const Str& my_grid, const Str& my_call, const Str& units, bool long_path = true);
Str show_log_web(const std::vector<Row>& qsos, const Str& my_grid, const Str& my_call, const Str& units, bool paths = false);
extern const std::vector<std::pair<Str, Str>> BAND_COLORS;
Str html_escape(const Str& s);
