// Logbook (log.db), configuration (config.db) and offline callbook (callbook.db). Same schema as the Python version.
#pragma once
#include "sqlite.h"

struct FieldDef { Str col, label, group; };
extern const std::vector<FieldDef> QSO_FIELDS;                    // fields_gen.cpp
extern const std::vector<std::pair<Str, Str>> DEFAULT_SETTINGS;   // fields_gen.cpp
const StrVec& QSO_COLUMNS();
// The log's search box: a date (20261226, or as dates are shown) or two with a dash between them; l at the end means
// local time, z (or nothing) UTC. `where` picks the contacts, `text` says what was understood.
struct DateSearch { Str where, text; Params params; };
std::optional<DateSearch> date_search(const Str& typed);
Str local_midnight_utc(const Str& yyyymmdd);   // the start of that local day as UTC YYYYMMDDHHMMSS, with the summer time of that year
Str next_day(const Str& yyyymmdd);
const std::set<Str>& NONSTANDARD_COLUMNS();   // AC Log (N3FJP) fields (the Other tab, and Initials): exported to files, not to QRZ
bool is_qso_column(const Str& col);

using Settings = std::map<Str, Str>;

class ConfigDB {
public:
    explicit ConfigDB(const Str& path);
    bool is_empty();
    Settings all();
    void set(const Settings& values);
    Db& conn() { return db_; }
    Str path;
private:
    Db db_;
};

struct WorkedStatus { bool new_dxcc = false, new_band = false, new_mode = false; };

class LogDB {
public:
    explicit LogDB(const Str& path = "", const Str& config_path = "");
    // Network > Client: the log lives on another computer; make_link opens one more connection to it
    LogDB(std::function<std::shared_ptr<DbRemote>()> make_link, const Str& config_path);
    bool remote() const { return (bool)make_link_; }
    // remote log while the server is away: new contacts are kept here (lan.cpp) and add_qso returns 0
    std::function<void(const Row&)> keep_offline;
    Settings get_settings();
    void set_settings(const Settings& values);

    static Row clean(const Row& qso);
    long long add_qso(const Row& qso, Db* conn = nullptr);
    void update_qso(long long id, const Row& qso, Db* conn = nullptr);
    void delete_qsos(const std::vector<long long>& ids);
    std::optional<Row> get_qso(long long id);
    std::vector<Row> search(const Str& text = "", int limit = 0, const Str& where_extra = "", const Params& extra = {}, const Str& columns = "*");
    std::vector<Row> previous_qsos(const Str& call);
    long long count();
    WorkedStatus worked_status(const Str& dxcc, const Str& band, const Str& mode);
    bool backup(const Str& dest) { return conn.backup_to(dest); }
    std::unique_ptr<Db> new_connection();   // separate connection for a worker thread

    Str path;
    Db conn;
    std::unique_ptr<ConfigDB> cfg;
private:
    std::function<std::shared_ptr<DbRemote>()> make_link_;
    void init();
    void migrate_settings();
    void drop_sig_columns(const std::set<Str>& existing);
};

class CallbookDB {
public:
    explicit CallbookDB(const Str& path = "");
    std::unique_ptr<Db> connect();
    Settings get_meta(Db* conn = nullptr);
    Str path;
};
