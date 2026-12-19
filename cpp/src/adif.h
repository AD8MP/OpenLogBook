// ADIF reading and writing, duplicate-aware import, and import field mapping (AC Log Other0-9 etc.).
#pragma once
#include "database.h"

#define APP_NAME "OpenLogBook"
#define APP_VERSION "1.43.0"

using AdifRecord = std::map<Str, Str>;   // upper-case ADIF field name -> value

std::vector<AdifRecord> parse_adif(const Str& utf8_text);
Row record_to_qso(const AdifRecord& rec);
Str qso_to_adif(const Row& q, bool standard_only = false);
Str adif_header();
int export_adif(const std::vector<Row>& qsos, const Str& path);
Str read_text_file_any(const Str& path);                 // UTF-8, or Latin-1 converted to UTF-8
std::vector<AdifRecord> read_adif_raw(const Str& path);

struct ImportResult { int added = 0, dupes = 0, invalid = 0; };
ImportResult import_qsos(LogDB& logdb, std::vector<Row>& qsos, bool skip_dupes = true,
                         const Row& defaults = {}, std::function<void(int, int)> progress = nullptr,
                         bool fill_blanks = false);

// ---------- field mapping ----------
extern const char* MAP_IGNORE;    // ""
extern const char* MAP_NOTES;     // "@notes"
extern const char* MAP_COMMENT;   // "@comment"
extern const std::set<Str> COPYABLE;
extern const std::set<Str> REF_COLUMNS;
struct UnknownField {
    Str field;
    int count = 0;
    std::vector<std::pair<Str, int>> top;   // most common values
    Str suggestion;
    bool stored = false;                     // OpenLogBook already keeps this field (copyable AC Log field)
};
std::vector<UnknownField> unknown_fields(const std::vector<AdifRecord>& records);
std::vector<Row> apply_field_map(const std::vector<AdifRecord>& records, const std::map<Str, Str>& mapping);
size_t utf8_len(const Str& s);              // code points
