#include "app.h"
#include "formlayout.h"
#include "undo.h"
#include "wsjtx.h"
#include "paintbox.h"
#include <unordered_map>
#include "clusters.h"
#include "lan.h"
#include "spots.h"
#include "net.h"
#include "adif.h"
#include "backup.h"
#include "mapview.h"
#include <regex>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <filesystem>

// ---------------------------------------------------------------- small helpers
const StrVec US_STATES = u::split_ws(
    "AL AK AZ AR CA CO CT DE FL GA HI ID IL IN IA KS KY LA ME MD MA MI MN MS MO MT NE NV NH NJ "
    "NM NY NC ND OH OK OR PA RI SC SD TN TX UT VT VA WA WV WI WY");

bool is_confirmed(const Row& q) {
    return u::get(q, "qsl_rcvd") == "Y" || u::get(q, "lotw_qsl_rcvd") == "Y" || u::get(q, "eqsl_qsl_rcvd") == "Y";
}
static StrVec split_calls(const Str& v) {   // "W1AW, K8ABC" -> each callsign once
    StrVec o;
    for (auto& p : u::split(u::replace_all(u::upper(v), ";", ","), ',', true)) {
        Str c = u::trim(p);
        if (!c.empty() && std::find(o.begin(), o.end(), c) == o.end()) o.push_back(c);
    }
    return o;
}
static Str refs_norm(const Str& v) {
    static const std::regex re(R"(\s*,\s*)");
    return std::regex_replace(u::upper(u::trim(v)), re, ",");
}
static Str fmt_w(double w) {
    if (w >= 10) return u::fmt("%.0f", w);
    Str s = u::fmt("%.1f", w);
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}
static Str fmt_g(double v) {   // Python {:+g}
    Str s = u::fmt("%+g", v);
    return s;
}

static const StrVec FORM_FIELDS = {"call", "date", "time_on", "time_off", "freq", "band", "mode", "rst_sent", "rst_rcvd",
                                   "tx_pwr", "name", "qth", "state", "cnty", "country", "gridsquare", "dxcc", "cqz", "ituz",
                                   "cont", "pota_ref", "sota_ref", "iota", "qsl_via", "contest_id", "stx_string",
                                   "srx_string", "stx", "srx", "comment", "wwff_ref", "my_pota_ref", "my_sota_ref", "my_wwff_ref",
                                   "prop_mode", "sat_name", "n3fjp_initials"};
static const StrVec LOG_FILTERS = {"All QSOs", "Not uploaded to QRZ", "Uploaded to QRZ", "QSL confirmed", "Not confirmed",
                                   "Today (UTC)", "Today (local time)", "Has notes"};
static const StrVec LOOKUP_FILL = {"name", "qth", "state", "cnty", "country", "gridsquare", "dxcc", "cqz", "ituz", "cont",
                                   "iota", "qsl_via"};
static Str serial_text(const Str& t);
static bool in(const StrVec& v, const Str& k) { return std::find(v.begin(), v.end(), k) != v.end(); }

const StrVec App::DEFAULT_CARRY = {"freq", "band", "mode", "tx_pwr", "contest_id", "prop_mode",
                                   "sat_name", "my_pota_ref", "my_sota_ref", "my_wwff_ref", "n3fjp_initials"};
const std::map<Str, Str>& App::FIELD_TITLES() {
    static std::map<Str, Str> m = {
        {"call", "Callsign"}, {"date", "Date (UTC)"}, {"time_on", "Time On"}, {"time_off", "Time Off"},
        {"freq", "Freq (MHz)"}, {"band", "Band"}, {"mode", "Mode"}, {"rst_sent", "RST Sent"}, {"rst_rcvd", "RST Rcvd"},
        {"tx_pwr", "Power (W)"}, {"contest_id", "Contest"}, {"stx_string", "Exch Sent"}, {"srx_string", "Exch Rcvd"}, {"stx", "Serial Sent"}, {"srx", "Serial Rcvd"},
        {"name", "Name"}, {"qth", "QTH / City"}, {"state", "State/Prov"}, {"cnty", "County"}, {"gridsquare", "Grid"},
        {"qsl_via", "QSL Via"}, {"country", "Country"}, {"dxcc", "DXCC #"}, {"cqz", "CQ zone"}, {"ituz", "ITU zone"},
        {"prop_mode", "Propagation"}, {"sat_name", "Satellite"}, {"iota", "IOTA"}, {"cont", "Continent"},
        {"comment", "Comment"}, {"pota_ref", "Their POTA park(s)"}, {"my_pota_ref", "My POTA park(s)"},
        {"sota_ref", "Their SOTA summit"}, {"my_sota_ref", "My SOTA summit"}, {"wwff_ref", "Their WWFF"},
        {"my_wwff_ref", "My WWFF"}, {"notes", "Notes (private)"}, {"n3fjp_initials", "Op (operator initials)"}};
    m["freq"] = "Freq (" + freq_unit() + ")";
    return m;
}

// ---------------------------------------------------------------- log list columns (View > Log columns)
const char* DEFAULT_LOG_COLUMNS =
    "date,time_on,call,band,freq,mode,rst_sent,rst_rcvd,name,state,country,gridsquare,distance,n3fjp_initials,my_pota_ref,pota_ref,comment_notes";
const std::vector<LogColumn>& log_column_catalog() {
    static const std::vector<LogColumn> v = {
        {"date", "Date", "Date (UTC)", 0, 0}, {"time_on", "UTC", "Time on (UTC)", 0, 0}, {"time_off", "Off", "Time off (UTC)", 0, 0},
        {"call", "Call", "Callsign", 0, 0}, {"band", "Band", "Band", 0, 0}, {"freq", "Freq", "Frequency", 0, 0},
        {"mode", "Mode", "Mode", 0, 0}, {"rst_sent", "Sent", "RST sent", 0, 0}, {"rst_rcvd", "Rcvd", "RST received", 0, 0},
        {"tx_pwr", "Pwr", "Power (W)", 0, 0}, {"name", "Name", "Name", 190, 80}, {"qth", "QTH", "QTH / city", 170, 80},
        {"state", "St", "State / province", 0, 0}, {"cnty", "County", "County", 150, 80}, {"country", "Country", "Country", 170, 80},
        {"dxcc", "DXCC", "DXCC number", 0, 0}, {"cqz", "CQ", "CQ zone", 0, 0}, {"ituz", "ITU", "ITU zone", 0, 0},
        {"cont", "Cont", "Continent", 0, 0}, {"gridsquare", "Grid", "Grid square", 0, 0}, {"distance", "Dist", "Distance", 0, 0},
        {"n3fjp_initials", "Op", "Op (operator initials)", 0, 0}, {"my_pota_ref", "My POTA", "My POTA park(s)", 130, 74},
        {"pota_ref", "Their POTA", "Their POTA park(s)", 130, 78}, {"my_sota_ref", "My SOTA", "My SOTA summit", 120, 70},
        {"sota_ref", "SOTA", "Their SOTA summit", 120, 70}, {"wwff_ref", "WWFF", "Their WWFF", 120, 70},
        {"iota", "IOTA", "IOTA", 0, 0}, {"contest_id", "Contest", "Contest", 130, 70}, {"stx_string", "Exch sent", "Exchange sent", 120, 70},
        {"srx_string", "Exch rcvd", "Exchange received", 120, 70},
        {"stx", "Ser sent", "Serial sent", 0, 0}, {"srx", "Ser rcvd", "Serial received", 0, 0}, {"class", "Class", "Class (Field Day)", 0, 0},
        {"arrl_sect", "Section", "ARRL section", 0, 0}, {"check", "Check", "Check (Sweepstakes)", 0, 0}, {"precedence", "Prec", "Precedence (Sweepstakes)", 0, 0},
        {"pfx", "Prefix", "WPX prefix", 0, 0}, {"my_name", "My name", "My name", 120, 70}, {"qsl_via", "QSL via", "QSL via", 120, 70},
        {"qsl_sent", "QSL S", "QSL card sent", 0, 0}, {"qsl_rcvd", "QSL R", "QSL card received", 0, 0},
        {"lotw_qsl_rcvd", "LoTW", "LoTW confirmed", 0, 0}, {"eqsl_qsl_rcvd", "eQSL", "eQSL confirmed", 0, 0},
        {"qrzcom_qso_upload_status", "QRZ", "Uploaded to QRZ", 0, 0}, {"prop_mode", "Prop", "Propagation mode", 0, 0},
        {"sat_name", "Satellite", "Satellite", 0, 0}, {"my_gridsquare", "My grid", "My grid square", 0, 0},
        {"my_rig", "My rig", "My rig", 150, 80}, {"my_antenna", "My antenna", "My antenna", 150, 80},
        {"comment", "Comment", "Comment", 400, 100}, {"notes", "Notes", "Notes (private)", 400, 100},
        {"comment_notes", "Comment / Notes", "Comment and notes together", 400, 100}};
    return v;
}
static const LogColumn* log_col(const Str& key) {
    for (auto& c : log_column_catalog()) if (c.key == key) return &c;
    return nullptr;
}

enum MenuId {
    M_IMPORT_ADIF = 100, M_IMPORT_QRZ, M_EXP_ALL, M_EXP_SHOWN, M_EXP_SEL, M_EXP_CSV, M_EXP_POTA, M_EXP_SOTA, M_BACKUP_NOW,
    M_BACKUP_AS, M_RESTORE, M_BACKUP_SET, M_DATA_FOLDER, M_EXIT,
    M_QRZ_UP_SEL, M_QRZ_UP_PENDING, M_QRZ_IMPORT, M_QRZ_TEST, M_QRZ_SET,
    M_DATA_ALL, M_DATA_CTY, M_DATA_FCC, M_DATA_ISED, M_DATA_FCCZIP, M_DATA_STATUS,
    M_MAP_CUR, M_MAP_SEL, M_MAP_ALL, M_MAP_ALLP, M_MAP_SHOWN, M_MAP_PLOT, M_CALC, M_STATS, M_SETTINGS, M_QSL, M_SPOTS_OFF,
    M_SPOTS_DOCK, M_SPOTS_WIN, M_GRIDS, M_EXP_WWFF, M_EXP_TILES, M_WWFF_MATCH,
    M_SMALL, M_KEYS, M_ABOUT, M_GUIDE, M_NET_OFF, M_NET_SERVER, M_NET_CLIENT, M_NET_STATUS, M_CONTACT, M_SPOT_MAP,
    M_UNDO, M_BULK, M_DEL_SEL, M_EDIT_SEL, M_LOOKUPS, M_WSJTX, M_UNUSED2, M_SOLAR, M_BANDPLAN, M_HEARS, M_LOG_COLS, M_TIME_STATS, M_RF_EXPOSURE, M_DATA_PARKS, M_FILL,
    M_CARDS, M_CARDS_DIR, M_EQSL_DL, M_EQSL_UP_SEL, M_EQSL_UP_PENDING,
    M_OPEN_LOG, M_OPEN_USUAL, M_DARK, M_NET_LOGS,
    M_SET_TAB = 200,     // Settings menu: one item per tab (200 + tab)
    M_SCHEME = 220,      // View > Color scheme (220 + n)
    M_LIMIT = 240,       // View > Contacts in log list (240 + n)
    M_DATA_EVERY = 250,  // Data > Update ALL offline data automatically: how often (250 + n), on which day (260 + n)
    M_DATA_DAY = 260,
    M_LOG_HEIGHT = 270,  // View > Height of the log list (270 + n)
    M_BUTTONS = 280,     // Tools > Advanced: the buttons that can be hidden (280 + n)
    M_DATE_PAT = 285,    // View > Date pattern (285 + n)
    M_FREQ_UNIT = 290,   // View > Frequency: the unit (290 + n) and the decimal places (293 + n)
    M_FREQ_DEC = 293,
    M_LAYOUT_DESIGN = 340, M_LAYOUT = 341,   // View > New Contact layout: the default (341) and the saved ones (342 + n)
    P_EDIT = 300, P_MAP, P_QRZPAGE, P_UP, P_QSLS, P_QSLR, P_LOTW, P_EQSL, P_EXPORT, P_DELETE, P_QSLCARD, P_SPOT
};

static const char* const MORE_BUTTONS[4][2] = {{"Rig Control", "btn_rig"}, {"Voice Key", "btn_voice"}, {"CW Keyer", "btn_cwkeyer"}, {"CW Decode", "btn_cwdecode"}};
static const char* const DATE_PATTERNS[3][2] = {{"YMD", "YMD   2026-12-31"}, {"MDY", "MDY   12/31/2026"}, {"DMY", "DMY   31/12/2026"}};
static const char* const FREQ_UNITS[2][2] = {{"MHz", "Megahertz   14.074.000"}, {"kHz", "Kilohertz   14074.0"}};
static const int LOG_HEIGHTS[] = {0, 15, 20, 25, 30, 35, 40, 50};   // percent of the window's height; 0: all that is left
static const int LOG_HEIGHT_USUAL = 30;
static const char* const DATA_EVERY[5][2] = {{"never", "Never"}, {"daily", "Daily"}, {"weekly", "Weekly"},
                                             {"2weeks", "Every 2 weeks"}, {"monthly", "Monthly, on the 1st"}};
static const char* const DAY_NAMES[7] = {"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
static Str schedule_text(const DataSchedule& d) {
    Str day = DAY_NAMES[d.day];
    return d.every == "daily" ? Str("every day") : d.every == "weekly" ? "every " + day : d.every == "2weeks" ? "every 2 weeks, on " + day
         : d.every == "monthly" ? Str("every month, on the 1st") : Str("never");
}

// ---------------------------------------------------------------- construction
App::App() {
    // Network > Client: the log is on another computer (this computer's own log.db is left alone)
    Str cfg_path = u::path_join(u::data_dir(), "config.db");
    Settings local;
    { ConfigDB c(cfg_path); local = c.all(); }
    if (u::get(local, "net_mode") == "client" && !u::get(local, "net_host").empty()) {
        lan::ClientHooks h;
        h.changed = [this](const Str& db) { if (db.empty()) log_changed_elsewhere(); else contest_changed(db); };
        h.state = [this](bool on) { if (hwnd) net_state(on); };
        lan::client_start(u::get(local, "net_host"), (int)u::to_int(u::get(local, "net_port")).value_or(lan::PORT),
                          u::get(local, "net_client_code"), u::upper(u::get(local, "op_initials")), h);
        log = std::make_unique<LogDB>([]() { return lan::client_link(); }, cfg_path);
        log->keep_offline = [](const Row& q) { lan::pending_add(q); };
    } else {
        Str p = u::env("HAMLOG_OPEN_LOG");   // set by File > Open for the program it starts
        SetEnvironmentVariableW(L"HAMLOG_OPEN_LOG", nullptr);
        if (!p.empty() && !u::file_exists(p)) p.clear();
        log = std::make_unique<LogDB>(p, cfg_path);
    }
    cb = std::make_unique<CallbookDB>();
    resolver = std::make_unique<CountryResolver>(*cb);
    settings = log->get_settings();
    read_shown();
    set_download_urls(settings);
    configure_qrz();
}
App::~App() {
    delete spot_dock;
    if (rig_stop_) { rig_stop_->store(true); if (rig_cv_) rig_cv_->notify_all(); }
}

void App::start() {
    ui::set_theme(u::get(settings, "color_scheme", "Standard"), u::get(settings, "color_dark") == "1");
    on_theme = [this]() {   // Station Information has colored text
        if (lookup_result_) render_info();
        else if (info_ && !several_calls() && u::trim(get("call")).empty()) clear_info();
    };
    bool small = u::get(settings, "main_small") == "1";
    create(Str(APP_NAME) + " " + APP_VERSION + " - Amateur Radio Logbook", small ? 1350 : 1360, small ? 670 : 920, nullptr, true, false,
           1260, small ? 560 : 700);
    if (other_log()) set_title(Str(APP_NAME) + " " + APP_VERSION + " - Amateur Radio Logbook - " + u::basename(log->path));
    build_menu();
    if (small) CheckMenuItem(menu_, M_SMALL, MF_BYCOMMAND | MF_CHECKED);
    build_ui();
    carry_from_log();
    serial_form();
    apply_tab_order();
    clear_form();
    refresh_log();
    on_close = [this]() { on_exit(); return false; };
    show(SW_SHOW);
    set_timer(1000, [this]() { tick(); });
    tick();
    start_rig();
    Str spots = u::get(settings, "spot_view", "off");
    if (spots == "dock" || spots == "window") after(300, [this, spots]() { set_spot_view(spots); });
    after(800, [this]() { first_run_checks(); });
    if (u::get(settings, "backup_startup") == "1" && !log->remote()) after(1500, [this]() { auto_backup("startup"); });
    wsjtx_apply();
    // Data > Update ALL offline data automatically: checked a minute after start, then every hour
    int first = (int)u::to_int(u::env("HAMLOG_FCC_CHECK_MS")).value_or(60000);
    after(first, [this]() { data_check(); set_timer(3600 * 1000, [this]() { data_check(); }); });
    if (log->remote()) {
        set_title(Str(APP_NAME) + " " + APP_VERSION + " - using the log on " + u::get(settings, "net_server_name", "the server"));
        ui::set_check(qrz_live_, false);
        ui::enable(qrz_live_, false);   // the server uploads
        if (!lan::client_online()) after(500, [this]() { net_state(false); });
        else if (lan::pending_count()) after(500, [this]() { net_state(true); });
    } else if (u::get(settings, "net_mode") == "server") start_server(true);
    update_net_ui();
}

void App::build_menu() {
    HMENU m = CreateMenu();
    auto add = [](HMENU h, int id, const Str& text) { AppendMenuW(h, MF_STRING, id, u::W(text).c_str()); };
    auto sep = [](HMENU h) { AppendMenuW(h, MF_SEPARATOR, 0, nullptr); };
    HMENU f = CreatePopupMenu();
    add(f, M_OPEN_LOG, "Open...");
    if (other_log()) add(f, M_OPEN_USUAL, "Open my usual log");
    sep(f);
    add(f, M_IMPORT_ADIF, "Import ADIF file...");
    add(f, M_IMPORT_QRZ, "Import QRZ Logbook (download)...");
    sep(f);
    add(f, M_EXP_ALL, "Export ADIF - entire log...");
    add(f, M_EXP_SHOWN, "Export ADIF - shown (filtered) QSOs...");
    add(f, M_EXP_SEL, "Export ADIF - selected QSOs...");
    add(f, M_EXP_CSV, "Export CSV - entire log...");
    sep(f);
    add(f, M_EXP_POTA, "Export POTA activation logs (pota.app upload)...");
    add(f, M_EXP_SOTA, "Export SOTA log (ADIF / CSV V2)...");
    add(f, M_EXP_WWFF, "Export WWFF activation logs...");
    add(f, M_EXP_TILES, "Export Tiles on the Air activation logs...");
    sep(f);
    HMENU bk = CreatePopupMenu();
    add(bk, M_BACKUP_NOW, "Back up now (to backup folder)");
    add(bk, M_BACKUP_AS, "Save a backup copy as...");
    add(bk, M_RESTORE, "Restore log from backup...");
    add(bk, M_BACKUP_SET, "Backup settings...");
    add(bk, M_DATA_FOLDER, "Open data folder");
    AppendMenuW(f, MF_POPUP, (UINT_PTR)bk, L"Backup");
    sep(f);
    add(f, M_EXIT, "Exit");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)f, L"File");
    HMENU ed = CreatePopupMenu();
    add(ed, M_UNDO, "Undo\tCtrl+Z");
    sep(ed);
    add(ed, M_EDIT_SEL, "Edit highlighted contact...");
    add(ed, M_BULK, "Bulk update of contacts...");
    add(ed, M_FILL, "Fill blanks from the databases...");
    add(ed, M_DEL_SEL, "Delete highlighted contacts...");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)ed, L"Edit");
    HMENU vw = CreatePopupMenu();
    layout_menu_ = CreatePopupMenu();
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)layout_menu_, L"New Contact layout");
    fill_layout_menu();
    add(vw, M_LOG_COLS, "Log columns...");
    HMENU lim = CreatePopupMenu();
    {
        const char* lims[] = {"All", "1000", "5000", "10000"};
        for (int i = 0; i < 4; i++) add(lim, M_LIMIT + i, i ? Str("Newest ") + u::commas(std::stoll(lims[i])) : Str("All"));
    }
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)lim, L"Contacts in log list");
    HMENU hgt = CreatePopupMenu();
    for (int i = 0; i < (int)std::size(LOG_HEIGHTS); i++) {
        add(hgt, M_LOG_HEIGHT + i, i ? u::fmt("%d%% of the window", LOG_HEIGHTS[i]) + (LOG_HEIGHTS[i] == LOG_HEIGHT_USUAL ? " (usual)" : "") : Str("All the room that is left"));
        if (!i) sep(hgt);
    }
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)hgt, L"Height of the log list");
    HMENU sch = CreatePopupMenu();
    {
        int i = 0;
        for (auto& c : ui::color_schemes()) add(sch, M_SCHEME + i++, c.first);
        sep(sch);
        add(sch, M_DARK, "Dark");
    }
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)sch, L"Color scheme");
    HMENU dp = CreatePopupMenu(), fq = CreatePopupMenu();
    for (int i = 0; i < 3; i++) add(dp, M_DATE_PAT + i, DATE_PATTERNS[i][1]);
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)dp, L"Date pattern");
    for (int i = 0; i < 2; i++) add(fq, M_FREQ_UNIT + i, FREQ_UNITS[i][1]);
    sep(fq);
    for (int i = 0; i < 6; i++) add(fq, M_FREQ_DEC + i, i ? u::fmt("%d decimal places", i + 1) : Str("1 decimal place"));
    AppendMenuW(vw, MF_POPUP, (UINT_PTR)fq, L"Frequency");
    add(vw, M_SMALL, "Small screen (1366 x 768)");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)vw, L"View");
    HMENU mp = CreatePopupMenu();
    add(mp, M_MAP_CUR, "Map current contact\tF6");
    add(mp, M_MAP_SEL, "Map selected QSOs");
    add(mp, M_MAP_ALL, "Map entire log");
    add(mp, M_MAP_ALLP, "Map entire log with paths");
    add(mp, M_MAP_SHOWN, "Map log's current search/filter");
    add(mp, M_MAP_PLOT, "Plot contacts on map (filters && styles)...");
    sep(mp);
    add(mp, M_SPOT_MAP, "Map of spots...");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)mp, L"Map");
    HMENU qs = CreatePopupMenu();
    add(qs, M_QSL, "Create QSL Cards...");
    sep(qs);
    add(qs, M_CARDS, "eQSL Viewer (My QSL Cards)...");
    add(qs, M_EQSL_DL, "Download new cards from eQSL.cc...");
    add(qs, M_CARDS_DIR, "Open the My QSL Cards folder");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)qs, L"QSL");
    HMENU t = CreatePopupMenu();
    add(t, M_CALC, "Distance / bearing calculator...");
    add(t, M_RF_EXPOSURE, "RF Exposure...");
    sep(t);
    add(t, M_NET_LOGS, "Net Logs...");
    add(t, M_WSJTX, "External Logging");
    sep(t);
    HMENU sp = CreatePopupMenu();
    add(sp, M_SPOTS_OFF, "Off");
    add(sp, M_SPOTS_DOCK, "In the New Contact block");
    add(sp, M_SPOTS_WIN, "In its own window");
    AppendMenuW(sp, MF_SEPARATOR, 0, nullptr);
    add(sp, M_SPOT_MAP, "Map of spots...");
    AppendMenuW(t, MF_POPUP, (UINT_PTR)sp, L"DX spots");
    add(t, M_SOLAR, "Solar flux && band conditions...");
    add(t, M_BANDPLAN, "Band plan...");
    add(t, M_HEARS, "Who hears me (PSKReporter / RBN map)...");
    sep(t);
    HMENU rp = CreatePopupMenu();
    add(rp, M_STATS, "Statistics && awards...");
    add(rp, M_TIME_STATS, "Contacts by time of day...");
    AppendMenuW(t, MF_POPUP, (UINT_PTR)rp, L"Reports");
    HMENU ad = CreatePopupMenu();
    for (int i = 0; i < 4; i++) add(ad, M_BUTTONS + i, MORE_BUTTONS[i][0]);
    AppendMenuW(t, MF_POPUP, (UINT_PTR)ad, L"Advanced");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)t, L"Tools");
    HMENU q = CreatePopupMenu();
    add(q, M_QRZ_UP_SEL, "Upload selected QSOs to QRZ Logbook");
    add(q, M_QRZ_UP_PENDING, "Upload all not-yet-uploaded QSOs to QRZ Logbook");
    sep(q);
    add(q, M_QRZ_IMPORT, "Import / sync from QRZ Logbook...");
    add(q, M_QRZ_TEST, "Test QRZ connections");
    sep(q);
    add(q, M_EQSL_UP_SEL, "Upload selected QSOs to eQSL.cc");
    add(q, M_EQSL_UP_PENDING, "Upload all not-yet-uploaded QSOs to eQSL.cc");
    add(q, M_EQSL_DL, "Download new cards from eQSL.cc...");
    sep(q);
    add(q, M_QRZ_SET, "QRZ and eQSL.cc settings...");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)q, L"Online Logs");
    HMENU d = CreatePopupMenu();
    add(d, M_DATA_ALL, "Update ALL offline data");
    sep(d);
    add(d, M_DATA_CTY, "Update country / DXCC prefixes (cty.csv)");
    add(d, M_DATA_FCC, "Update USA callsigns (FCC ULS, ~190 MB)");
    add(d, M_DATA_ISED, "Update Canada callsigns (ISED)");
    add(d, M_DATA_PARKS, "Update POTA park list");
    add(d, M_DATA_FCCZIP, "Import FCC l_amat.zip from disk...");
    HMENU au = CreatePopupMenu();
    for (int i = 0; i < 5; i++) add(au, M_DATA_EVERY + i, DATA_EVERY[i][1]);
    sep(au);
    for (int i = 0; i < 7; i++) add(au, M_DATA_DAY + i, Str("On ") + DAY_NAMES[i]);
    AppendMenuW(d, MF_POPUP, (UINT_PTR)au, L"Update ALL offline data automatically");
    sep(d);
    add(d, M_GRIDS, "Update grids from POTA parks...");
    add(d, M_WWFF_MATCH, "Fill in My WWFF from POTA parks...");
    sep(d);
    add(d, M_DATA_STATUS, "Offline database status");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)d, L"Data");
    HMENU ct = CreatePopupMenu();
    contest_menu_ = ct;
    fill_contest_menu();
    AppendMenuW(m, MF_POPUP, (UINT_PTR)ct, L"Contest");
    HMENU nw = CreatePopupMenu();
    add(nw, M_NET_OFF, "Off - this computer only");
    add(nw, M_NET_SERVER, "Server - share this log with other computers");
    add(nw, M_NET_CLIENT, "Client - use the log on another computer...");
    sep(nw);
    add(nw, M_NET_STATUS, "Status, code and computers...");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)nw, L"Network");
    HMENU se = CreatePopupMenu();
    add(se, M_SETTINGS, "All settings...");
    sep(se);
    {
        const char* tabs[] = {"Station", "Online Data", "Rig control", "Backup", "Tab order", "Carry forward", "Spotting", "External Logging",
                              "Download addresses", "Dups"};
        for (int i = 0; i < 10; i++) add(se, M_SET_TAB + i, Str(tabs[i]) + "...");
    }
    sep(se);
    add(se, M_LOOKUPS, "Lookup methods...");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)se, L"Settings");
    HMENU h = CreatePopupMenu();
    add(h, M_GUIDE, "User's Guide\tF1");
    add(h, M_KEYS, "Keyboard shortcuts");
    sep(h);
    add(h, M_CONTACT, "Contact the Creator");
    add(h, M_ABOUT, "About");
    AppendMenuW(m, MF_POPUP, (UINT_PTR)h, L"Help");
    SetMenu(hwnd, m);
    menu_ = m;
    undo_changed();
    view_menu_checks();
    data_menu_checks();

    on_menu(M_OPEN_LOG, [this]() { open_log(); });
    on_menu(M_OPEN_USUAL, [this]() { open_log(usual_log()); });
    on_menu(M_IMPORT_ADIF, [this]() { import_adif(); });
    on_menu(M_IMPORT_QRZ, [this]() { import_qrz_logbook(); });
    on_menu(M_EXP_ALL, [this]() { export_adif("all"); });
    on_menu(M_EXP_SHOWN, [this]() { export_adif("shown"); });
    on_menu(M_EXP_SEL, [this]() { export_adif("selected"); });
    on_menu(M_EXP_CSV, [this]() { export_csv(); });
    on_menu(M_EXP_POTA, [this]() { open_pota_export(this); });
    on_menu(M_EXP_SOTA, [this]() { open_sota_export(this); });
    on_menu(M_EXP_WWFF, [this]() { open_wwff_export(this); });
    on_menu(M_EXP_TILES, [this]() { open_tiles_export(this); });
    on_menu(M_WWFF_MATCH, [this]() { open_wwff_match(this); });
    on_menu(M_BACKUP_NOW, [this]() { auto_backup("manual", true); });
    on_menu(M_BACKUP_AS, [this]() { backup_db(); });
    on_menu(M_RESTORE, [this]() {
        if (log->remote()) { ui::info(this, "Restore a backup on the server computer: the log is kept there."); return; }
        restore_backup();
    });
    on_menu(M_BACKUP_SET, [this]() { open_settings(3); });
    on_menu(M_DATA_FOLDER, []() { u::open_shell(u::data_dir()); });
    on_menu(M_EXIT, [this]() { on_exit(); });
    on_menu(M_QRZ_UP_SEL, [this]() { upload_qrz("selected"); });
    on_menu(M_QRZ_UP_PENDING, [this]() { upload_qrz("pending"); });
    on_menu(M_QRZ_IMPORT, [this]() { import_qrz_logbook(); });
    on_menu(M_QRZ_TEST, [this]() { test_qrz(); });
    on_menu(M_QRZ_SET, [this]() { open_settings(1); });
    on_menu(M_DATA_ALL, [this]() { update_data({"cty", "ised", "pota_parks", "fcc"}); });
    on_menu(M_DATA_PARKS, [this]() { update_data({"pota_parks"}); });
    on_menu(M_DATA_CTY, [this]() { update_data({"cty"}); });
    on_menu(M_DATA_FCC, [this]() { update_data({"fcc"}); });
    on_menu(M_DATA_ISED, [this]() { update_data({"ised"}); });
    on_menu(M_DATA_FCCZIP, [this]() { import_fcc_file(); });
    on_menu(M_DATA_STATUS, [this]() { show_data_status(); });
    for (int i = 0; i < 5; i++) on_menu(M_DATA_EVERY + i, [this, i]() { set_data_schedule({DATA_EVERY[i][0], data_schedule(settings).day}); });
    for (int i = 0; i < 7; i++) on_menu(M_DATA_DAY + i, [this, i]() { set_data_schedule({data_schedule(settings).every, i}); });
    on_menu(M_MAP_CUR, [this]() { map_current(); });
    on_menu(M_MAP_SEL, [this]() { map_log("selected"); });
    on_menu(M_MAP_ALL, [this]() { map_log("all"); });
    on_menu(M_MAP_ALLP, [this]() { map_log("all", true); });
    on_menu(M_MAP_SHOWN, [this]() { map_log("shown"); });
    on_menu(M_MAP_PLOT, [this]() { get_map()->raise(); });
    on_menu(M_CALC, [this]() { open_calculator(this); });
    on_menu(M_STATS, [this]() { open_stats(this); });
    on_menu(M_SETTINGS, [this]() { open_settings(0); });
    for (int i = 0; i < 10; i++) on_menu(M_SET_TAB + i, [this, i]() { open_settings(i); });
    on_menu(M_LAYOUT_DESIGN, [this]() { open_form_layouts(this); });
    on_menu(M_LOG_COLS, [this]() { open_log_columns(this); });
    for (int i = 0; i < 4; i++)
        on_menu(M_LIMIT + i, [this, i]() {
            static const char* lims[] = {"All", "1000", "5000", "10000"};
            settings["log_limit"] = lims[i];
            log->set_settings({{"log_limit", lims[i]}});
            view_menu_checks();
            refresh_log();
        });
    {
        int i = 0;
        for (auto& c : ui::color_schemes()) {
            Str name = c.first;
            on_menu(M_SCHEME + i++, [this, name]() {
                settings["color_scheme"] = name;
                log->set_settings({{"color_scheme", name}});
                apply_theme(name);
                view_menu_checks();
            });
        }
    }
    on_menu(M_DARK, [this]() {
        settings["color_dark"] = u::get(settings, "color_dark") == "1" ? "0" : "1";
        log->set_settings({{"color_dark", settings["color_dark"]}});
        apply_theme(u::get(settings, "color_scheme", "Standard"));
        view_menu_checks();
    });
    for (int i = 0; i < 3; i++) on_menu(M_DATE_PAT + i, [this, i]() { set_shown("date_pattern", DATE_PATTERNS[i][0]); });
    for (int i = 0; i < 2; i++) on_menu(M_FREQ_UNIT + i, [this, i]() { set_shown("freq_unit", FREQ_UNITS[i][0]); });
    for (int i = 0; i < 6; i++) on_menu(M_FREQ_DEC + i, [this, i]() { set_shown("freq_decimals", std::to_string(i + 1)); });
    on_menu(M_QSL, [this]() { open_qsl_card(this, selected_ids()); });
    on_menu(M_CARDS, [this]() { open_card_viewer(this); });
    on_menu(M_CARDS_DIR, [this]() { open_cards_folder(this); });
    on_menu(M_EQSL_DL, [this]() { download_eqsl(this, this); });
    on_menu(M_EQSL_UP_SEL, [this]() { upload_eqsl(this, "selected"); });
    on_menu(M_EQSL_UP_PENDING, [this]() { upload_eqsl(this, "pending"); });
    on_menu(M_SPOTS_OFF, [this]() { set_spot_view("off"); });
    on_menu(M_SPOTS_DOCK, [this]() { set_spot_view("dock"); });
    on_menu(M_SPOTS_WIN, [this]() { set_spot_view("window"); });
    on_menu(M_SPOT_MAP, [this]() {
        if (!spot_win && !spot_dock) set_spot_view("window");   // the map shows the spotter's list
        open_spot_map(this);
    });
    on_menu(M_GRIDS, [this]() { open_grid_update(this); });
    on_menu(M_LOOKUPS, [this]() { open_lookup_methods(this, this); });
    for (int i = 0; i < 4; i++) on_menu(M_BUTTONS + i, [this, i]() {
        const Str k = MORE_BUTTONS[i][1], v = u::get(settings, k, "1") == "0" ? "1" : "0";
        settings[k] = v;
        log->set_settings({{k, v}});
        show_buttons();
        relayout();
    });
    on_menu(M_WSJTX, [this]() {
        settings["wsjtx_enabled"] = u::get(settings, "wsjtx_enabled") == "1" ? "0" : "1";
        log->set_settings({{"wsjtx_enabled", settings["wsjtx_enabled"]}});
        start_rig();   // left to WSJT-X, or connected again
        wsjtx_apply();
    });
    on_menu(M_UNDO, [this]() { undo(); });
    on_menu(M_BULK, [this]() { open_bulk_update(this); });
    on_menu(M_FILL, [this]() { open_fill_blanks(this); });
    on_menu(M_DEL_SEL, [this]() { delete_selected(); });
    on_menu(M_EDIT_SEL, [this]() { edit_selected(); });
    spot_view_changed(u::get(settings, "spot_view", "off"));
    on_menu(M_KEYS, [this]() { show_shortcuts(); });
    on_menu(M_GUIDE, [this]() { open_guide(); });
    on_menu(M_CONTACT, []() { open_guide("Contact the Creator"); });
    on_menu(M_NET_OFF, [this]() { set_net_mode("off"); });
    on_menu(M_NET_SERVER, [this]() { set_net_mode("server"); });
    on_menu(M_NET_CLIENT, [this]() { set_net_mode("client"); });
    on_menu(M_NET_STATUS, [this]() { open_network_window(); });
    contest_menu_actions();
    on_menu(M_SOLAR, [this]() { open_solar(this); });
    on_menu(M_BANDPLAN, [this]() { open_bandplan(this); });
    on_menu(M_NET_LOGS, [this]() { open_net_logs(this); });
    on_menu(M_TIME_STATS, [this]() { open_time_stats(this); });
    on_menu(M_RF_EXPOSURE, [this]() { open_rf_exposure(this); });
    on_menu(M_HEARS, [this]() { open_hears(this); });
    on_menu(M_SMALL, [this]() { set_small(!small_); });
    for (int i = 0; i < (int)std::size(LOG_HEIGHTS); i++) on_menu(M_LOG_HEIGHT + i, [this, i]() {
        settings["log_height"] = std::to_string(LOG_HEIGHTS[i]);
        log->set_settings({{"log_height", settings["log_height"]}});
        relayout();
    });
    on_menu(M_ABOUT, [this]() {
        ui::info(this, Str(APP_NAME) + " " + APP_VERSION + "\nAmateur radio logbook for Windows, by AD8MP\n\n"
                       "OpenLogBook keeps a record of your radio contacts on your own computer. Type a callsign and it finds the name, "
                       "location, distance and beam heading, reads frequency and mode from your radio, and saves the contact.\n\n"
                       "It also handles POTA, SOTA and WWFF activity, live DX spots, maps, QSL cards, award totals, backups and the "
                       "QRZ Logbook. Logging and lookups work without the internet once the offline data is downloaded.\n\n"
                       "To learn how to use it, choose Help > User's Guide (F1).\n\n"
                       "Data sources\n"
                       "Callsigns: FCC, ISED, country-files.com, QRZ.com, HamQTH.com\n"
                       "Parks: pota.app\nSpots: spothole.app\nWeather: Open-Meteo\nSolar data: N0NBH, hamqsl.com\n"
                       "Who hears me: PSKReporter, Reverse Beacon Network\n"
                       "Maps: Natural Earth, NASA, OpenStreetMap / Leaflet\n"
                       "Radio data for Rig Control: wfview, (C) W6EL and M0VSE, GPL v3\n\n"
                       "Free software under the GNU GPL v3. See LICENSE.txt and THIRD-PARTY-NOTICES.txt.",
                 "About OpenLogBook");
    });
}

// ---------------------------------------------------------------- layout
void App::build_ui() {
    using namespace ui;
    small_ = u::get(settings, "main_small") == "1";
    root.margin = S(8);
    root.vgap = S(4);
    root.col_weight(0, 1);
    root.before_place = [this](int room) {
        if (serial_state_) show_buttons();   // beside or below, by the width there is
        log_height(room);
    };
    Grid* top = root.add_grid(0, 0, NSEW);
    top->col_weight(0, 2);   // extra width: 2/3 to the form, 1/3 to Station Information / Previous QSOs
    top->col_weight(1, 1);
    top->hgap = S(8);
    top->row_weight(0, 1);
    HWND formbox = group(" New Contact ");
    HWND infobox = group(" Station Information ");
    // the block: form boxes (and beside them the DX spotter, if wanted), radio meters, buttons
    Grid* g = block_ = top->add_group(formbox, 0, 0, NSEW);
    g->col_weight(0, 1);
    g->row_weight(0, 1);
    form_ = g->add_grid(0, 0, NSEW);
    dock_ = g->add_grid(0, 1, NSEW);
    int lh = line_h(f_small), eh = edit_h();
    auto lab = [&](const Str& key, const Str& t) { lbl_[key] = label(t, f_small, SS_ENDELLIPSIS); };
    auto ent = [&](const Str& key, const Str& t) { lab(key, t); fld[key] = edit(); };
    auto cmb = [&](const Str& key, const Str& t, const StrVec& vals) { lab(key, t); fld[key] = combo(vals, true); };
    lab("call", "Callsign");
    fld["call"] = edit("", ES_UPPERCASE, f_call);
    dupe_ = label("", f_small_bold);
    color(dupe_, RGB(0xb0, 0, 0));
    ent("time_on", "Time On");
    ent("date", "Date (UTC)");
    ent("time_off", "Time Off");
    realtime_ = check("Real-time", u::get(settings, "realtime", "1") == "1", [this]() {
        settings["realtime"] = ui::checked(realtime_) ? "1" : "0";
        log->set_settings({{"realtime", settings["realtime"]}});
    });
    clock_utc_ = label("", f_mono_big);
    clock_loc_ = label("", f_mono_big);
    weather_ = label("", f_mono_bold, SS_ENDELLIPSIS | SS_NOPREFIX);
    wind_ = label("", f_mono_bold, SS_ENDELLIPSIS | SS_NOPREFIX);
    ent("freq", FIELD_TITLES().at("freq"));
    cmb("band", "Band", BAND_NAMES());
    cmb("mode", "Mode", MODES());
    ent("rst_sent", "RST Sent");
    ent("rst_rcvd", "RST Rcvd");
    ent("tx_pwr", "Power (W)");
    ent("contest_id", "Contest");
    ent("stx_string", "Exch Sent");
    ent("srx_string", "Exch Rcvd");
    for (auto& [k, t] : std::vector<std::pair<Str, Str>>{{"stx", "Serial Sent"}, {"srx", "Serial Rcvd"}}) {
        lab(k, t);
        fld[k] = edit("", ES_NUMBER);
        SendMessageW(fld[k], EM_LIMITTEXT, 6, 0);
    }
    ent("name", "Name");
    ent("qth", "QTH / City");
    ent("state", "State/Prov");
    ent("cnty", "County");
    ent("gridsquare", "Grid");
    ent("qsl_via", "QSL Via");
    ent("country", "Country");
    ent("dxcc", "DXCC #");
    ent("cqz", "CQ");
    ent("ituz", "ITU");
    cmb("prop_mode", "Propagation", {"", "SAT", "EME", "ES", "F2", "TEP", "TR", "MS", "AUR", "AS", "BS", "FAI", "ION", "LOS",
                                     "RPT", "INTERNET", "GWAVE"});
    ent("sat_name", "Satellite");
    ent("iota", "IOTA");
    ent("cont", "Cont.");
    ent("comment", "Comment (exported/uploaded)");
    lab("n3fjp_initials", "Op");   // who is logging: filled from Settings > Station > Operator initials
    fld["n3fjp_initials"] = edit(u::upper(u::get(settings, "op_initials")), ES_UPPERCASE);
    SendMessageW(fld["n3fjp_initials"], EM_LIMITTEXT, 6, 0);
    park_box_ = group(" Parks / Summits (POTA \xC2\xB7 SOTA \xC2\xB7 WWFF) ");
    for (auto k : {"pota_ref", "my_pota_ref", "sota_ref", "my_sota_ref", "wwff_ref", "my_wwff_ref"}) ent(k, "");
    // typed in capitals only (Callsign and Op are made that way above)
    for (auto k : {"state", "mode", "stx_string", "srx_string", "pota_ref", "my_pota_ref", "sota_ref", "my_sota_ref",
                   "wwff_ref", "my_wwff_ref", "iota"}) {
        HWND h = fld[k];
        COMBOBOXINFO ci{sizeof ci};
        if (GetComboBoxInfo(h, &ci) && ci.hwndItem) h = ci.hwndItem;   // Mode: the box you type in
        SetWindowLongPtrW(h, GWL_STYLE, GetWindowLongPtrW(h, GWL_STYLE) | ES_UPPERCASE);
    }
    act_lbl_ = label("", f_small, SS_ENDELLIPSIS);
    lab("notes", "Notes (private)");
    fld["notes"] = memo("", false, f_normal);
    layout_form(false);
    build_radio_panel(g);
    // buttons
    Grid* bt = g->add_grid(14, 0, EW, 2, 1, {0, S(4), 0, 0});
    bt->hgap = S(3);
    bt->give = S(10);
    int bh = button_h();
    int col = 0;
    auto btn = [&](const Str& t, std::function<void()> fn, bool big = false) {
        HWND b = button(t, fn, big);
        bt->add(b, 0, col++, button_w(t) - S(8) + (big ? S(16) : 0), bh + (big ? S(4) : 0), W_);
    };
    {   // same colour as the other buttons; bold text marks it as the main action
        HWND lb = button("Log QSO  (Enter)", [this]() { save_qso(); });
        SendMessageW(lb, WM_SETFONT, (WPARAM)ui::f_bold, TRUE);
        bt->add(lb, 0, col++, ui::text_w("Log QSO  (Enter)", ui::f_bold) + S(24), bh, W_);
    }
    btn("Clear (Esc)", [this]() { clear_form(); });
    btn("Lookup (F5)", [this]() { do_lookup(true); });
    lookup_btn_ = bt->items.back().hwnd;
    btn("Map (F6)", [this]() { map_current(); });
    map_btn_ = bt->items.back().hwnd;
    btn("QRZ.com page", [this]() { open_qrz_page(); });
    btn("Tune rig", [this]() { tune_rig(true); });
    btn("Rig Control", [this]() { open_rig_panel(this); });
    more_btn_[0] = rig_btn_ = bt->items.back().hwnd;
    btn("Voice Key", [this]() { open_voice_key(this); });
    more_btn_[1] = voice_btn_ = bt->items.back().hwnd;
    btn("CW Keyer", [this]() { open_cw_keyer(this); });
    more_btn_[2] = bt->items.back().hwnd;
    btn("CW Decode", [this]() { open_cw_decoder(this); });
    more_btn_[3] = bt->items.back().hwnd;
    bt->col_weight(col, 1);   // the serial number sent, at the right: see show_buttons
    serial_chk_ = check("Serial sent", u::get(settings, "serial_on") == "1", [this]() {
        settings["serial_on"] = ui::checked(serial_chk_) ? "1" : "0";
        log->set_settings({{"serial_on", settings["serial_on"]}});
        if (ui::checked(serial_chk_)) serial_form();
        else if (serial_text(get("stx")) == serial_text(ui::text(serial_box_))) set("stx", "");
    });
    serial_box_ = edit("", ES_NUMBER | ES_CENTER);
    SendMessageW(serial_box_, EM_LIMITTEXT, 6, 0);
    serial_set((int)u::to_int(u::get(settings, "serial_next", "1")).value_or(1));
    on_command(serial_box_, [this](int code) { if (code == EN_KILLFOCUS) serial_set(serial_next()); });
    buttons_ = bt;
    button_items_ = bt->items;
    show_buttons();

    // info panel
    Grid* ig = top->add_group(infobox, 0, 1, NSEW);
    ig->margin = S(6);
    ig->col_weight(0, 1);
    ig->row_weight(0, 3);
    ig->row_weight(2, 2);
    info_ = rich();
    info_grid_ = ig;
    ig->add(info_, 0, 0, char_w(f_mono) * 46 + S(16), line_h(f_mono) * (small_ ? 6 : 13), NSEW);
    HWND pl = label("Previous QSOs with this station", f_small);
    ig->add(pl, 1, 0, text_w("Previous QSOs with this station", f_small) + S(12), lh, W_, 1, 1, {0, S(6), 0, 0});
    prev_.attach(this, listview(LVS_NOSORTHEADER));
    prev_.columns({"Date", "UTC", "Band", "Mode", "Rcvd"}, {82, 48, 50, 60, 45});
    prev_.sortable = false;
    prev_.row_bg = [this](int r) { return prev_row_bg(r); };
    prev_.row_color = [this](int r) { return prev_row_bg(r) == CLR_DEFAULT ? CLR_DEFAULT : RGB(255, 255, 255); };
    ig->add(prev_.hwnd, 2, 0, S(300), small_ ? S(60) : S(110), NSEW);

    // log bar
    Grid* bar = root.add_grid(1, 0, EW, 1, 1, {0, S(4), 0, 0});
    bar->hgap = S(4);
    HWND sl = label("Search log:");
    bar->add(sl, 0, 0, text_w("Search log:") + S(10), eh, W_);   // it still fits when the row gives a little
    search_ = edit();
    bar->add(search_, 0, 1, edit_w(27), eh, W_);
    SendMessageW(search_, EM_SETCUEBANNER, FALSE, (LPARAM)L"Text, or a date: 20261231");
    filter_ = combo(LOG_FILTERS, false, "All QSOs", [this]() { refresh_log(); });
    bar->add(filter_, 0, 2, edit_w(23), eh, W_);
    int c = 3;
    for (auto& [t, fn] : std::vector<std::pair<Str, std::function<void()>>>{
             {"Edit", [this]() { edit_selected(); }},
             {"Delete", [this]() { delete_selected(); }},
             {"Upload to QRZ", [this]() { upload_qrz("selected"); }},
             {"Map selected", [this]() { map_log("selected"); }},
             {"Map all", [this]() { map_log("all"); }},
             {"QSL card", [this]() { open_qsl_card(this, selected_ids()); }}}) {
        HWND b = button(t, fn);
        bar->add(b, 0, c++, button_w(t), bh, W_);
    }
    qrz_live_ = check("Also send to QRZ", u::get(settings, "qrz_upload_live") == "1",
                      [this]() { live_upload_changed(); });
    bar->add(qrz_live_, 0, c++, text_w("Also send to QRZ") + S(26), bh, W_, 1, 1, {S(6), 0, 0, 0});
    bar->give = S(8);
    bar->col_weight(c, 1);
    count_lbl_ = label("");
    bar->add(count_lbl_, 0, c, text_w("9,999 QSOs, 12/31/2026 - 12/31/2026 local") + S(4), line_h(), E_);
    SendMessageW(count_lbl_, WM_SETFONT, (WPARAM)f_normal, 0);
    SetWindowLongW(count_lbl_, GWL_STYLE, GetWindowLongW(count_lbl_, GWL_STYLE) | SS_RIGHT);

    // log list
    logv_.attach(this, listview());
    build_log_columns();
    logv_.on_dblclick = [this]() { edit_selected(); };
    logv_.on_rclick = [this](int x, int y) { log_menu(x, y); };
    logv_.on_key = [this](int vk) { if (vk == VK_DELETE) delete_selected(); };
    root.add(logv_.hwnd, 2, 0, S(800), small_ ? S(100) : S(200), NSEW);

    // status bar
    Grid* sb = root.add_grid(3, 0, EW);
    sb->col_weight(0, 1);
    sb->hgap = S(10);
    status_ = label("Ready", nullptr, SS_ENDELLIPSIS);
    sb->add(status_, 0, 0, S(300), line_h() + S(4), EW);
    net_lbl_ = label("", nullptr, SS_NOTIFY | SS_CENTER | SS_ENDELLIPSIS | SS_NOPREFIX);
    sb->add(net_lbl_, 0, 1, text_w("Server not reachable - 999 waiting") + S(12), line_h() + S(4), E_);
    on_command(net_lbl_, [this](int code) { if (code == STN_CLICKED) open_network_window(); });
    rig_lbl_ = label("Rig: off", nullptr, SS_NOTIFY | SS_CENTER | SS_ENDELLIPSIS);
    sb->add(rig_lbl_, 0, 2, S(560), line_h() + S(4), E_);
    on_command(rig_lbl_, [this](int code) { if (code == STN_CLICKED && rig_state_ == "lost") reconnect_rig(); });
    utc_lbl_ = label("", f_mono_bold);
    sb->add(utc_lbl_, 0, 3, text_w("UTC 2026-12-11  23:59:59", f_mono_bold) + S(8), line_h() + S(4), E_);

    // default tab order = creation order of the form boxes
    default_tab_order = {"call", "time_on", "date", "time_off", "freq", "band", "mode", "rst_sent", "rst_rcvd", "tx_pwr",
                         "contest_id", "stx_string", "srx_string", "stx", "srx", "name", "qth", "state", "cnty", "gridsquare",
                         "qsl_via", "country", "dxcc", "cqz", "ituz", "prop_mode", "sat_name", "iota", "cont", "comment", "n3fjp_initials",
                         "pota_ref", "my_pota_ref", "sota_ref", "my_sota_ref", "wwff_ref", "my_wwff_ref", "notes"};

    // change / focus notifications
    for (auto& [k, h] : fld) {
        Str key = k;
        bool is_cb = key == "band" || key == "mode" || key == "prop_mode";
        if (is_cb) {
            HWND cbh = h;
            on_command(h, [this, key, cbh](int code) {
                if (code == CBN_SELCHANGE) {
                    int i = (int)SendMessageW(cbh, CB_GETCURSEL, 0, 0);
                    if (i >= 0) {
                        int n = (int)SendMessageW(cbh, CB_GETLBTEXTLEN, i, 0);
                        std::wstring w(n + 1, 0);
                        SendMessageW(cbh, CB_GETLBTEXT, i, (LPARAM)&w[0]);
                        w.resize(n);
                        ui::set_text(cbh, u::N(w));
                    }
                    if (key == "band") band_selected();
                    if (key == "mode") mode_changed();
                } else if (code == CBN_KILLFOCUS && key == "mode") {
                    mode_changed();
                } else if (code == CBN_KILLFOCUS && key == "band") {   // typed, not picked
                    update_dupe();
                }
            });
            continue;
        }
        on_command(h, [this, key](int code) {
            if (code == EN_CHANGE) {
                if (key == "call") call_changed();
                else if (key == "freq") freq_changed();
                else if (key == "gridsquare") grid_changed();
                else if (key == "my_pota_ref" || key == "my_sota_ref") update_activation();
                if (key == "pota_ref" || key == "my_pota_ref" || key == "sota_ref" || key == "wwff_ref") {   // once typing pauses
                    if (park_timer_) kill_timer(park_timer_);
                    park_timer_ = after(700, [this]() { park_timer_ = 0; parks_changed(); });
                }
            } else if (code == EN_KILLFOCUS) {
                if (key == "call") {
                    ui::post([this]() { stamp_time_on(); });   // after the focus change completes
                    do_lookup();
                }
                else if (key == "freq") set("freq", get("freq") == freq_exact_ ? freq_exact_ : freq_kept(get("freq")));
                else if (key == "date") set("date", get("date"));
                else if (u::ends(key, "_ref")) {
                    ref_upper(key);
                    parks_changed();
                }
            }
        });
    }
    on_command(search_, [this](int code) {
        if (code != EN_CHANGE) return;
        if (refresh_timer_) kill_timer(refresh_timer_);
        refresh_timer_ = after(250, [this]() { refresh_timer_ = 0; refresh_log(); });
    });
    clear_info();
}

// Arrange the form boxes over the whole New contact block, or (DX spots beside them) over its left half.
// Both follow the tab order from left to right.
void App::layout_form(bool docked) {
    using namespace ui;
    const Str want = form_layout_name();
    custom_ = false;
    if (want != "Default") for (auto& l : form_layouts()) if (l.name == want) { layout_saved(l, docked); return; }
    docked_ = docked;
    Grid* g = form_;
    g->clear();
    dock_->clear();
    block_->halves = docked;
    const int lh = line_h(f_small), eh = edit_h(), ncol = docked ? 6 : 9;
    for (int c = 0; c < ncol; c++) g->col_weight(c, 1);
    g->row_weight(13, docked ? 0 : 1);   // the notes take the height that is left
    // box `key` at column c of line `line`, `chars` wide, over `span` columns; its label is above it
    auto put = [&](int line, int c, const Str& key, int chars, int span = 1) {
        HWND l = lbl_[key], e = fld[key];
        bool cb = key == "band" || key == "mode" || key == "prop_mode", call = key == "call", notes = key == "notes";
        if (!call) g->add(l, line * 2, c, text_w(ui::text(l), f_small) + S(4), lh, W_, span, 1, {S(3), 0, S(3), 0});
        int w = call ? edit_w(14, f_call) / 2 : edit_w(chars) + (cb ? S(18) : 0);
        int h = call ? (small_ ? eh : edit_h(f_call)) : notes && !docked && !small_ ? line_h() * 2 + S(8) : eh;
        g->add(e, line * 2 + 1, c, w, h, notes && !docked ? NSEW : EW, span, 1, {S(3), 0, S(3), small_ ? S(1) : S(6)});
    };
    SendMessageW(fld["call"], WM_SETFONT, (WPARAM)(small_ ? f_call_low : f_call), TRUE);
    put(0, 0, "call", 14, 2);
    Grid* over = g->add_grid(0, 0, EW, 2, 1, {S(3), 0, S(3), 0});   // above the callsign: its label, then DUPE in the rest
    over->add(lbl_["call"], 0, 0, text_w(ui::text(lbl_["call"]), f_small) + S(8), lh, W_);
    over->add(dupe_, 0, 1, S(80), lh, EW);
    over->col_weight(1, 1);
    put(0, 2, "time_on", 8);
    put(0, 3, "date", 11);
    put(0, 4, "time_off", 8);
    g->add(realtime_, 1, 5, text_w("Real-time") + S(26), eh, W_, 1, 1, {S(3), 0, 0, S(6)});
    Grid* clk = docked ? dock_->add_grid(0, 0, EW, 1, 1, {S(10), 0, 0, S(4)}) : g->add_grid(0, 6, NSEW, 3, 2, {S(10), 0, 0, S(small_ ? 1 : 6)});
    clock_grid_ = clk;
    place_clocks(false);
    put(1, 0, "freq", 10);
    put(1, 1, "band", 7);
    put(1, 2, "mode", 9);
    put(1, 3, "rst_sent", 6);
    put(1, 4, "rst_rcvd", 6);
    put(1, 5, "tx_pwr", 6);
    int parks_row;
    if (docked) {
        put(2, 0, "contest_id", 10, 2);
        // the exchanges and serial numbers: four boxes of the same size
        Grid* x = g->add_grid(4, 2, EW, 4, 2);
        const StrVec four = {"stx_string", "srx_string", "stx", "srx"};
        int w = edit_w(6);
        for (auto& k : four) w = std::max(w, text_w(ui::text(lbl_[k]), f_small) + S(4));
        for (int i = 0; i < 4; i++) {
            x->col_weight(i, 1);
            x->add(lbl_[four[i]], 0, i, w, lh, W_, 1, 1, {S(3), 0, S(3), 0});
            x->add(fld[four[i]], 1, i, w, eh, EW, 1, 1, {S(3), 0, S(3), small_ ? S(1) : S(6)});
        }
        put(3, 0, "name", 16, 2);
        put(3, 2, "qth", 16, 2);
        put(3, 4, "state", 6);
        put(3, 5, "cnty", 8);
        put(4, 0, "gridsquare", 8);
        put(4, 1, "qsl_via", 8);
        put(4, 2, "country", 16, 2);
        put(4, 4, "dxcc", 6);
        put(4, 5, "cqz", 4);
        put(5, 0, "ituz", 4);
        put(5, 1, "prop_mode", 8);
        put(5, 2, "sat_name", 10, 2);
        put(5, 4, "iota", 8);
        put(5, 5, "cont", 4);
        put(6, 0, "comment", 20, 3);
        put(6, 3, "notes", 14, 2);
        put(6, 5, "n3fjp_initials", 5);
        parks_row = 14;
    } else {
        put(1, 6, "contest_id", 10);
        put(1, 7, "stx_string", 8);
        put(1, 8, "srx_string", 8);
        put(2, 0, "name", 16, 2);
        put(2, 2, "qth", 16, 2);
        put(2, 4, "state", 6);
        put(2, 5, "cnty", 12, 2);
        put(2, 7, "gridsquare", 8);
        put(2, 8, "qsl_via", 8);
        put(3, 0, "country", 16, 2);
        put(3, 2, "dxcc", 6);
        put(3, 3, "cqz", 4);
        put(3, 4, "ituz", 4);
        put(3, 5, "prop_mode", 8);
        put(3, 6, "sat_name", 10);
        put(3, 7, "iota", 8);
        put(3, 8, "cont", 4);
        put(4, 0, "comment", 40, 6);
        put(4, 6, "stx", 6);
        put(4, 7, "srx", 6);
        put(4, 8, "n3fjp_initials", 5);
        parks_row = 10;
        put(6, 0, "notes", 40, 9);
    }
    Grid* pf = g->add_group(park_box_, parks_row, 0, EW, ncol, 1, {S(3), 0, S(3), small_ ? S(2) : S(6)});
    pf->margin = small_ ? S(3) : S(6);
    struct P { const char* key; const char* text; const char* brief; int w; };
    const P parks[] = {{"pota_ref", "Their POTA park(s)", "Their POTA", 14}, {"my_pota_ref", "My POTA park(s)", "My POTA", 14},
                       {"sota_ref", "Their SOTA summit", "Their SOTA", 13}, {"my_sota_ref", "My SOTA summit", "My SOTA", 13},
                       {"wwff_ref", "Their WWFF", "Their WWFF", 10}, {"my_wwff_ref", "My WWFF", "My WWFF", 10}};
    for (int i = 0; i < 6; i++) {
        int gap = !docked && (i == 2 || i == 4) ? S(16) : S(3);
        Str t = docked ? parks[i].brief : parks[i].text;
        set_text(lbl_[parks[i].key], t);
        pf->add(lbl_[parks[i].key], 0, i, text_w(t, f_small) + S(2), lh, W_, 1, 1, {gap, 0, S(3), 0});
        pf->add(fld[parks[i].key], 1, i, edit_w(docked ? 10 : parks[i].w), eh, EW, 1, 1, {gap, 0, S(3), 0});
        pf->col_weight(i, 1);
    }
    if (small_) ShowWindow(act_lbl_, SW_HIDE);   // the parks hint line is left out on a small screen
    else {
        pf->add(act_lbl_, 2, 0, S(docked ? 300 : 600), lh, EW, 6, 1, {S(3), S(2), S(3), 0});
        ShowWindow(act_lbl_, SW_SHOW);
    }
    show_boxes();
}
// The clocks and the weather: under each other, or side by side in a maximized window.
void App::place_clocks(bool side) {
    using namespace ui;
    Grid* clk = clock_grid_;
    const int cw = text_w("UTC    Wed 2026-12-11  23:59:59", f_mono_big), ch = line_h(f_mono_big), wh = line_h(f_mono_bold);
    const int ww = std::max(text_w("-14xF / -26xC  RH 100%  Clouds 100%", f_mono_bold), text_w("Wind WNW 125, gusting up to 150 km/h", f_mono_bold));
    clk->clear();
    clk->add(clock_utc_, 0, 0, cw, ch, side ? W_ : EW);
    clk->add(clock_loc_, 1, 0, cw, ch, side ? W_ : EW);
    clk->add(weather_, side ? 0 : 2, side ? 1 : 0, ww, wh, EW, 1, 1, {side ? S(16) : 0, 0, 0, 0});
    clk->add(wind_, side ? 1 : 3, side ? 1 : 0, ww, wh + (side ? 0 : S(2)), EW, 1, 1, {side ? S(16) : 0, 0, 0, 0});
    clk->col_weight(side ? 1 : 0, 1);
    clocks_need_ = cw + S(16) + ww;
    wx_side_ = side;
    if (docked_ || custom_) return;
    for (auto& it : form_->items)   // the default form: side by side they begin right after Real-time
        if (it.sub == clk) {
            it.c = side ? 5 : 6;
            it.cs = side ? 4 : 3;
            it.pad.l = side ? text_w("Real-time") + S(26) + S(16) : S(10);
        }
}
// Side by side when the window is maximized and there is room for it
void App::fit_clocks() {
    if (!clock_grid_ || IsIconic(hwnd)) return;
    const bool was = wx_side_;
    bool side = IsZoomed(hwnd);
    if (side && (docked_ || custom_)) {
        RECT a, b;
        GetWindowRect(clock_utc_, &a);
        GetWindowRect(was ? weather_ : clock_utc_, &b);
        side = b.right - a.left >= clocks_need_;
    } else if (side) {
        if (!was) place_clocks(true);
        RECT c;
        GetClientRect(hwnd, &c);
        side = root.measure().cx <= c.right;
    }
    if (side != wx_side_) place_clocks(side);
    if (wx_side_ == was) return;
    relayout();
    fit_prev_columns();
    fit_log_columns(false);
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);   // Wine keeps pieces of the boxes that moved
}
// A saved layout: rows of 36 units, each box at its place. What the form holds, and how it works, is the same.
void App::layout_saved(const FormLayout& l, bool docked) {
    using namespace ui;
    docked_ = docked;
    custom_ = true;
    Grid* g = form_;
    g->clear();
    dock_->clear();
    block_->halves = docked;
    g->equal = FORM_UNITS;
    g->equal_w = docked ? 0 : S(780);
    FormBoxes v = docked ? l.dock : l.full;
    std::sort(v.begin(), v.end(), [](const FormBox& a, const FormBox& b) { return std::make_pair(a.row, a.x) < std::make_pair(b.row, b.x); });
    shown_.clear();
    form_order_.clear();
    const FormBox* notes = form_box(v, "notes");
    const int lh = line_h(f_small), eh = edit_h(), under = small_ ? S(1) : S(6), tall = !docked && notes ? notes->row + notes->h - 1 : -1;
    if (tall >= 0) g->row_weight(tall * 2 + 1, 1);   // the notes take the height that is left
    clock_grid_ = nullptr;
    auto clocks = [&](Grid* clk) {
        clock_grid_ = clk;
        place_clocks(false);
    };
    if (docked) { clocks(dock_->add_grid(0, 0, EW, 1, 1, {S(10), 0, 0, S(4)})); shown_.insert(BOX_CLOCK); }
    static const std::map<Str, std::pair<Str, Str>> parks = {   // the label when there is room for it, and when not
        {"pota_ref", {"Their POTA park(s)", "Their POTA"}}, {"my_pota_ref", {"My POTA park(s)", "My POTA"}}, {"sota_ref", {"Their SOTA summit", "Their SOTA"}},
        {"my_sota_ref", {"My SOTA summit", "My SOTA"}}, {"wwff_ref", {"Their WWFF", "Their WWFF"}}, {"my_wwff_ref", {"My WWFF", "My WWFF"}}};
    SendMessageW(fld["call"], WM_SETFONT, (WPARAM)(small_ ? f_call_low : f_call), TRUE);
    for (auto& b : v) {
        const int r = b.row * 2;
        const int side = b.row == tall ? EW | N_ : EW;   // beside notes that grow, a box stays under its label
        shown_.insert(b.key);
        if (b.key == BOX_REALTIME) { g->add(realtime_, r + 1, b.x, 0, eh, side, b.w, 1, {S(3), 0, 0, under}); continue; }
        if (b.key == BOX_PARKS_TODAY) { g->add(act_lbl_, r + 1, b.x, 0, lh, side, b.w, 1, {S(3), S(2), S(3), S(2)}); continue; }
        if (b.key == BOX_CLOCK) { clocks(g->add_grid(r, b.x, EW | N_, b.w, 2, {S(10), 0, 0, under})); continue; }
        if (!fld.count(b.key)) make_extra(b.key);
        form_order_.push_back(b.key);
        if (b.key == "call") {
            Grid* over = g->add_grid(r, b.x, EW, b.w, 1, {S(3), 0, S(3), 0});
            over->add(lbl_["call"], 0, 0, text_w(ui::text(lbl_["call"]), f_small) + S(8), lh, W_);
            over->add(dupe_, 0, 1, S(80), lh, EW);
            over->col_weight(1, 1);
            g->add(fld["call"], r + 1, b.x, 0, small_ ? eh : edit_h(f_call), side, b.w, 1, {S(3), 0, S(3), under});
            continue;
        }
        if (auto p = parks.find(b.key); p != parks.end()) set_text(lbl_[b.key], docked || b.w < 6 ? p->second.second : p->second.first);
        g->add(lbl_[b.key], r, b.x, 0, lh, EW, b.w, 1, {S(3), 0, S(3), 0});
        const bool n = b.key == "notes";
        g->add(fld[b.key], r + 1, b.x, 0, n ? b.h * eh + (b.h - 1) * (lh + under) : eh, n ? NSEW : side, b.w, n ? b.h * 2 - 1 : 1, {S(3), 0, S(3), under});
    }
    show_boxes();
}
void App::show_boxes() {
    static std::set<Str> before;   // hidden until now
    std::set<Str> gone;
    auto vis = [](HWND h, bool on) { ShowWindow(h, on ? SW_SHOWNA : SW_HIDE); };
    for (auto& [k, h] : fld) {
        const bool on = form_shows(k);
        if (!on) gone.insert(k);
        vis(h, on);
        vis(lbl_[k], on);
    }
    vis(dupe_, true);
    vis(park_box_, !custom_);
    if (custom_) vis(act_lbl_, form_shows(BOX_PARKS_TODAY));
    vis(realtime_, form_shows(BOX_REALTIME));
    for (HWND h : {clock_utc_, clock_loc_, weather_, wind_}) vis(h, form_shows(BOX_CLOCK));
    // Something typed before must not be logged from a box that is out of sight. What the program fills in itself stays.
    static const std::set<Str> own = {"freq", "band", "mode", "tx_pwr", "rst_sent", "rst_rcvd", "n3fjp_initials", "stx"};
    bool parks = false;
    for (auto& k : gone) {
        if (before.count(k) || own.count(k) || in(LOOKUP_FILL, k) || get(k).empty()) continue;
        if ((k == "date" || k == "time_on") && ui::checked(realtime_)) continue;
        if (k == "comment") { place_note_.clear(); parks = true; }
        parks |= u::ends(k, "_ref");
        set(k, "");
    }
    before = gone;
    if (parks) parks_changed();
}
void App::make_extra(const Str& key) {
    static const std::set<Str> capitals = {"station_callsign", "operator", "my_state", "arrl_sect", "class", "precedence", "pfx", "qsl_sent", "qsl_rcvd",
                                           "lotw_qsl_sent", "lotw_qsl_rcvd", "eqsl_qsl_sent", "eqsl_qsl_rcvd"};
    lbl_[key] = label(form_box_title(key), ui::f_small, SS_ENDELLIPSIS);
    fld[key] = edit("", capitals.count(key) ? ES_UPPERCASE : 0);
    extra_.insert(key);
}
// About my own station: an empty box shows in grey what is logged if nothing is typed
void App::extra_hints() {
    for (const char* k : {"station_callsign", "operator", "my_gridsquare", "my_state", "my_cnty", "my_rig", "my_antenna"}) {
        if (!extra_.count(k)) continue;
        const Str v = !strcmp(k, "my_gridsquare") ? my_grid() : u::get(settings, k);
        SendMessageW(fld[k], EM_SETCUEBANNER, TRUE, (LPARAM)u::W(v).c_str());
    }
}
std::vector<FormLayout> App::form_layouts() { return read_form_layouts(u::get(settings, "form_layouts")); }
Str App::form_layout_name() {
    const Str n = u::get(settings, "form_layout");
    if (!n.empty()) for (auto& l : form_layouts()) if (l.name == n) return n;
    return "Default";
}
StrVec App::form_extras_shown() {
    StrVec o;
    if (custom_) for (auto& k : form_order_) if (extra_.count(k)) o.push_back(k);
    return o;
}
void App::save_form_layouts(const std::vector<FormLayout>& v) {
    settings["form_layouts"] = write_form_layouts(v);
    log->set_settings({{"form_layouts", settings["form_layouts"]}});
    fill_layout_menu();
}
void App::use_form_layout(const Str& name) {
    settings["form_layout"] = name == "Default" ? "" : name;
    log->set_settings({{"form_layout", settings["form_layout"]}});
    fill_layout_menu();
    form_again();
    apply_tab_order();
    extra_hints();
    update_activation();
    if (!IsZoomed(hwnd) && !IsIconic(hwnd)) {   // higher, when it needs more rows
        relayout();
        RECT r;
        GetWindowRect(hwnd, &r);
        if (r.bottom - r.top < ui::S(minh_)) {
            SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, ui::S(minh_), SWP_NOMOVE | SWP_NOZORDER);
            fit_on_screen();
        }
    }
    relayout();
    fit_clocks();
    RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
    HWND f = GetFocus();
    if (!f || !IsWindowVisible(f)) SetFocus(fld["call"]);
    status("New Contact layout: " + form_layout_name());
}
int App::form_rows_fit(bool docked) {
    using namespace ui;
    const RECT wa = usable_area(hwnd);
    RECT fr{0, 0, 100, 100};
    AdjustWindowRectEx(&fr, GetWindowLongW(hwnd, GWL_STYLE), TRUE, GetWindowLongW(hwnd, GWL_EXSTYLE));
    int log_h = 0;
    for (auto& x : root.items) if (x.hwnd == logv_.hwnd) log_h = x.ph;
    const int form = form_->measure().cy, block = block_->measure().cy, info = info_grid_->measure().cy;
    const int others = root.measure().cy - log_h + S(76) - std::max(block, info) + (block - form);   // all but the form, with a low log list
    const int room = wa.bottom - wa.top - (fr.bottom - fr.top - 100) - others - S(docked ? 10 : 24);
    const int row = line_h(f_small) + edit_h() + S(small_ ? 1 : 6);
    return std::clamp(room / row, 7, FORM_ROWS);
}
void App::fill_layout_menu() {
    if (!layout_menu_) return;
    while (GetMenuItemCount(layout_menu_) > 0) DeleteMenu(layout_menu_, 0, MF_BYPOSITION);
    StrVec names = {"Default"};
    for (auto& l : form_layouts()) names.push_back(l.name);
    const Str now = form_layout_name();
    for (size_t i = 0; i < names.size(); i++) {
        AppendMenuW(layout_menu_, MF_STRING | (names[i] == now ? MF_CHECKED : 0), M_LAYOUT + i, u::W(u::replace_all(names[i], "&", "&&")).c_str());
        on_menu(M_LAYOUT + (int)i, [this, n = names[i]]() { ui::post([this, n]() { use_form_layout(n); }); });
        if (!i && names.size() > 1) AppendMenuW(layout_menu_, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(layout_menu_, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(layout_menu_, MF_STRING, M_LAYOUT_DESIGN, L"Design layouts...");
}

// The log list gets its part of the window, but never so much that something else finds no room.
void App::log_height(int room) {
    using namespace ui;
    Item* it = nullptr;
    for (auto& x : root.items) if (x.hwnd == logv_.hwnd) it = &x;
    if (!it) return;
    int part = (int)u::to_int(u::get(settings, "log_height")).value_or(LOG_HEIGHT_USUAL), at = -1;
    for (int i = 0; i < (int)std::size(LOG_HEIGHTS); i++) if (LOG_HEIGHTS[i] == part) at = i;
    if (at < 0) for (int i = 0; i < (int)std::size(LOG_HEIGHTS); i++) if (LOG_HEIGHTS[i] == (part = LOG_HEIGHT_USUAL)) at = i;
    CheckMenuRadioItem(menu_, M_LOG_HEIGHT, M_LOG_HEIGHT + (int)std::size(LOG_HEIGHTS) - 1, M_LOG_HEIGHT + at, MF_BYCOMMAND);
    it->ph = 0;
    const int least = S(76), others = root.measure().cy;   // the header and three contacts
    const int left = std::max(least, room - others);
    it->ph = part ? std::clamp(room * part / 100, least, left) : left;
    root.row_weight(0, part ? 1 : 0);
    root.row_weight(2, part ? 0 : 1);
    RECT fr{0, 0, 100, others + least};
    AdjustWindowRectEx(&fr, GetWindowLongW(hwnd, GWL_STYLE), TRUE, GetWindowLongW(hwnd, GWL_EXSTYLE));
    minh_ = MulDiv(fr.bottom - fr.top, 1000, S(1000)) + 1;   // the window cannot be made too low for everything
}

void App::form_again() {
    if (spot_dock) {   // the spot list sits in the form's grid: build it again around the new form
        delete spot_dock;
        spot_dock = nullptr;
        layout_form(true);
        spot_dock = new_spot_dock(this, dock_);
    } else layout_form(docked_);
}
// View > Small screen: tighter form, shorter boxes, so the whole window fits a 1366 x 768 screen with its taskbar
void App::set_small(bool on) {
    using namespace ui;
    small_ = on;
    settings["main_small"] = on ? "1" : "0";
    log->set_settings({{"main_small", settings["main_small"]}});
    CheckMenuItem(menu_, M_SMALL, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
    for (auto& it : root.items)
        if (it.hwnd == logv_.hwnd) it.ph = on ? S(100) : S(200);
    for (auto& it : info_grid_->items) {
        if (it.hwnd == info_) it.ph = line_h(f_mono) * (on ? 6 : 13);
        if (it.hwnd == prev_.hwnd) it.ph = on ? S(60) : S(110);
    }
    minh_ = on ? 560 : docked_ ? 720 : 700;
    form_again();
    if (on && !IsZoomed(hwnd) && !IsIconic(hwnd)) {   // show the small size now, even on a big screen
        RECT r;
        GetWindowRect(hwnd, &r);
        SetWindowPos(hwnd, nullptr, 0, 0, std::min<int>(r.right - r.left, S(1366)), std::min<int>(r.bottom - r.top, S(720)),
                     SWP_NOMOVE | SWP_NOZORDER);
        fit_on_screen();
    } else if (!on && !IsZoomed(hwnd) && !IsIconic(hwnd)) {   // back to the full layout: grow to the size it needs
        SIZE need = root.measure();
        RECT fr{0, 0, need.cx, need.cy}, r;
        AdjustWindowRectEx(&fr, GetWindowLongW(hwnd, GWL_STYLE), TRUE, GetWindowLongW(hwnd, GWL_EXSTYLE));
        GetWindowRect(hwnd, &r);
        SetWindowPos(hwnd, nullptr, 0, 0, std::max<int>(r.right - r.left, fr.right - fr.left),
                     std::max<int>(r.bottom - r.top, fr.bottom - fr.top), SWP_NOMOVE | SWP_NOZORDER);
        fit_on_screen();
    }
    relayout();
    fit_clocks();
    InvalidateRect(hwnd, nullptr, TRUE);
}
// Where the DX spotter shows: "off", "dock" (right half of the New contact block) or "window".
void App::set_spot_view(const Str& view) {
    if (view != "window" && spot_win) { spot_win->close_view(); spot_win = nullptr; }
    if (view != "dock" && spot_dock) {
        delete spot_dock;
        spot_dock = nullptr;
        layout_form(false);
        minw_ = 1260; minh_ = small_ ? 560 : 700;
        relayout();
    }
    spot_view_changed(view);
    if (view == "dock" && !spot_dock) {
        layout_form(true);
        spot_dock = new_spot_dock(this, dock_);
        minw_ = 1340; minh_ = small_ ? 560 : 720;
        RECT r;
        GetWindowRect(hwnd, &r);
        int w = std::max<int>(r.right - r.left, ui::S(minw_)), h = std::max<int>(r.bottom - r.top, ui::S(minh_));
        if ((w > r.right - r.left || h > r.bottom - r.top) && !IsIconic(hwnd))
            SetWindowPos(hwnd, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER);
        relayout();
    } else if (view == "window") {
        if (spot_win) spot_win->front();
        else spot_win = new_spot_window(this);
    }
    fit_clocks();
    apply_tab_order();
    fit_prev_columns();
    fit_log_columns(false);
    update_dupe();
    update_activation();
}
void App::spot_view_changed(const Str& view) {
    Settings v = {{"spot_view", view}};
    for (auto& [k, x] : v) settings[k] = x;
    log->set_settings(v);
    CheckMenuRadioItem(menu_, M_SPOTS_OFF, M_SPOTS_WIN, view == "dock" ? M_SPOTS_DOCK : view == "window" ? M_SPOTS_WIN : M_SPOTS_OFF, MF_BYCOMMAND);
}

void App::build_radio_panel(ui::Grid* g) {
    using namespace ui;
    Grid* rp = g->add_grid(13, 0, EW, 2, 1, {S(3), 0, S(3), S(4)});
    rp->hgap = S(6);
    int h = line_h() + S(6);
    lamp_ = label(" RIG OFF ", f_small_bold, SS_CENTER | SS_CENTERIMAGE | SS_NOTIFY);
    color(lamp_, RGB(255, 255, 255), RGB(0x9e, 0x9e, 0x9e));
    rp->add(lamp_, 0, 0, S(86), h, W_);
    on_command(lamp_, [this](int code) { if (code == STN_CLICKED) reconnect_rig(); });
    rp_set_ = label("Set: --", nullptr, SS_CENTERIMAGE);
    rp->add(rp_set_, 0, 1, text_w("Set: 1500 W") + S(10), h, W_, 1, 1, {S(6), 0, 0, 0});
    rp_swr_ = label("SWR --", f_mono, SS_CENTER | SS_CENTERIMAGE);
    rp->add(rp_swr_, 0, 2, text_w("SWR >5.0", f_mono) + S(12), h, W_);
    rp_peak_ = label("Peak this QSO: --", f_small_bold, SS_CENTERIMAGE);
    rp->add(rp_peak_, 0, 3, text_w("Peak this QSO: 1500 W", f_small_bold) + S(6), h, W_, 1, 1, {S(6), 0, 0, 0});
    HWND sl = label("S:", nullptr, SS_CENTERIMAGE);
    rp->add(sl, 0, 4, text_w("S:"), h, W_, 1, 1, {S(6), 0, 0, 0});
    s_bar_ = std::make_shared<PaintBox>();
    s_bar_->create(this);
    s_bar_->paint = [this](Gdiplus::Graphics& g, int w, int h) {
        // As on a meter's scale: the bar is red up to S4, yellow from S5 to S7 and green from S8
        static const struct { int to; COLORREF c; } ZONES[] = {{60, RGB(0xe5, 0x39, 0x35)}, {100, RGB(0xfb, 0xc0, 0x2d)}, {241, RGB(0x43, 0xa0, 0x47)}};
        auto col = [](COLORREF c) { return Gdiplus::Color(GetRValue(c), GetGValue(c), GetBValue(c)); };
        g.SetSmoothingMode(Gdiplus::SmoothingModeNone);
        g.Clear(col(ui::paper(RGB(0xe6, 0xe6, 0xe6))));
        int from = 0;
        for (auto& z : ZONES) {
            int x0 = from * w / 241, x1 = std::min(z.to, s_level_) * w / 241;
            if (x1 > x0) { Gdiplus::SolidBrush b(col(z.c)); g.FillRectangle(&b, x0, 0, x1 - x0, h); }
            from = z.to;
        }
        Gdiplus::Pen edge(col(ui::paper(RGB(0xbc, 0xbc, 0xbc))));
        g.DrawRectangle(&edge, 0, 0, w - 1, h - 1);
    };
    rp->add(s_bar_->hwnd, 0, 5, S(110), S(16), W_);
    rp_s_ = label("--", f_mono, SS_CENTERIMAGE);
    rp->add(rp_s_, 0, 6, text_w("S9+60dB", f_mono) + S(10), h, W_);
}

// ---------------------------------------------------------------- field access
Str App::get(const Str& k) {
    auto it = fld.find(k);
    if (it == fld.end()) return "";
    Str t = ui::text(it->second);
    if (k == "notes") t = u::replace_all(t, "\r\n", "\n");
    if (extra_.count(k)) {
        if (is_date_field(k)) { const Str d = parse_date(t); return d.empty() ? t : d; }
        return is_freq_field(k) ? freq_typed(t, "") : t;
    }
    if (k == "freq") return freq_typed(t, freq_exact_);   // MHz and YYYY-MM-DD, however they are shown
    if (k == "date") {
        const Str d = parse_date(t);
        return d.empty() ? t : d.substr(0, 4) + "-" + d.substr(4, 2) + "-" + d.substr(6);
    }
    return t;
}
void App::set(const Str& k, const Str& v) {
    auto it = fld.find(k);
    if (it == fld.end()) return;
    if (k == "notes") ui::set_text(it->second, u::replace_all(u::replace_all(v, "\r\n", "\n"), "\n", "\r\n"));
    else if (k == "freq") {
        freq_exact_ = v;
        ui::set_text(it->second, fmt_freq(v));
    } else if (k == "date") {
        const Str d = parse_date(v);
        ui::set_text(it->second, d.empty() ? v : fmt_date(d));
    } else ui::set_text(it->second, extra_.count(k) ? field_shown(k, v) : v);
}
void App::read_shown() {
    const Str p = u::get(settings, "date_pattern", "YMD");
    u::shown.date = p == "MDY" ? 'M' : p == "DMY" ? 'D' : 'Y';
    u::shown.khz = u::get(settings, "freq_unit", "MHz") == "kHz";
    u::shown.dec = std::clamp((int)u::to_int(u::get(settings, "freq_decimals", "3")).value_or(3), 1, 6);
}
void App::set_shown(const Str& key, const Str& value) {
    const Str f = get("freq"), d = get("date"), band = get("band");
    std::map<Str, Str> more;
    for (auto& k : extra_) if (is_date_field(k) || is_freq_field(k)) more[k] = get(k);
    settings[key] = value;
    log->set_settings({{key, value}});
    read_shown();
    set("freq", f);
    set("date", d);
    set("band", band);
    for (auto& [k, v] : more) { set(k, v); ui::set_text(lbl_[k], form_box_title(k)); }
    ui::set_text(lbl_["freq"], FIELD_TITLES().at("freq"));
    view_menu_checks();
    tick();
    log_w_.clear();   // the columns are measured again
    refresh_log();
    if (several_calls()) render_calls();
    else if (lookup_result_) render_info();
    for (SpotView* v : {spot_win, spot_dock}) if (v) v->units_changed();
}
Str App::key_of(HWND h) {
    for (int i = 0; i < 2 && h; i++) {
        for (auto& [k, w] : fld) if (w == h) return k;
        h = GetParent(h);   // edit inside a combo box
    }
    return "";
}
void App::status(const Str& s) { ui::set_text(status_, s); }
// Real-time mode: the contact starts when the callsign is entered and the cursor moves on to another box.
void App::stamp_time_on() {
    if (!ui::checked(realtime_) || u::trim(get("call")).empty() || !u::trim(get("time_on")).empty()) return;
    HWND f = GetFocus();
    if (!f || f == fld["call"] || !(f == hwnd || IsChild(hwnd, f))) return;   // focus left OpenLogBook, not moved within it
    u::DT now = u::utc_now();
    set("date", u::strftime_dt(now, "%Y-%m-%d"));
    set("time_on", u::strftime_dt(now, "%H:%M"));
}

// ---------------------------------------------------------------- keyboard
bool App::pre_translate(MSG& m) {
    if (m.message == WM_LBUTTONDOWN) {
        Str k = key_of(m.hwnd);
        if (k == "time_on" || k == "time_off") ui::post([this, k]() { time_click(k); });
        return false;
    }
    if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return false;
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    int vk = (int)m.wParam;
    Str k = key_of(m.hwnd);
    HWND combo_parent = GetParent(m.hwnd);
    bool dropped = false;
    if (k == "band" || k == "mode" || k == "prop_mode") dropped = SendMessageW(fld[k], CB_GETDROPPEDSTATE, 0, 0) != 0;
    else if (combo_parent && SendMessageW(combo_parent, CB_GETDROPPEDSTATE, 0, 0)) dropped = true;
    if (vk == VK_RETURN) {
        if (dropped) return false;
        if (spot_dock && spot_dock->enter(m.hwnd)) return true;
        if (ctrl) { save_qso(); return true; }
        if (k == "call") { call_enter(); return true; }
        if (k == "freq") { tune_rig(false); return true; }
        if (k == "notes") return false;
        if (m.hwnd == serial_box_) { SetFocus(fld["call"]); return true; }
        if (!k.empty()) { save_qso(); return true; }
        return false;
    }
    if (vk == VK_TAB && !k.empty() && !ctrl) { tab_move(k, shift ? -1 : 1); return true; }
    if (vk == VK_ESCAPE) { if (dropped) return false; if (keyer_stop()) return true; clear_form(); return true; }
    if (vk == VK_F12 || (ctrl && vk == 'S')) { save_qso(); return true; }
    if (vk == VK_F3 && !(m.lParam & (1 << 30))) { spot_last_contact(this, last_logged_); return true; }
    if (vk == VK_F5) { do_lookup(true); return true; }
    if (vk == VK_F6) { map_current(); return true; }
    if (vk == VK_F1) { open_guide(); return true; }
    if (vk == VK_F2) { SetFocus(fld["call"]); return true; }
    if (ctrl && vk == 'Z' && !shift) {   // in a text box Ctrl+Z undoes typing; elsewhere it undoes the last log change
        wchar_t cls[32] = L"";
        GetClassNameW(m.hwnd, cls, 32);
        if (_wcsicmp(cls, L"Edit") && _wcsicmp(cls, L"RichEdit20W") && _wcsicmp(cls, L"RICHEDIT50W")) { undo(); return true; }
    }
    return false;
}

// Tools > Advanced: a button that is unticked goes, and the ones after it move up
void App::show_buttons() {
    std::vector<ui::Item> v;
    const int last = button_items_.back().c + 1;   // the column that takes the width left over
    int c = 0;
    for (auto it : button_items_) {
        bool on = true;
        for (int i = 0; i < 4; i++) if (it.hwnd == more_btn_[i]) {
            on = u::get(settings, MORE_BUTTONS[i][1], "1") != "0";
            CheckMenuItem(menu_, M_BUTTONS + i, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
            ShowWindow(it.hwnd, on ? SW_SHOW : SW_HIDE);
        }
        if (!on) continue;
        it.c = c++;
        v.push_back(it);
    }
    // the serial number sent: at the right of the buttons, or below them when the window is too narrow
    const bool ser = serial_shown();
    ShowWindow(serial_chk_, ser ? SW_SHOW : SW_HIDE);
    ShowWindow(serial_box_, ser ? SW_SHOW : SW_HIDE);
    if (ser) {
        const int cw = ui::text_w("Serial sent") + ui::S(26), bw = ui::edit_w(6), eh = ui::edit_h();
        auto place = [&](int how) {
            buttons_->items = v;
            const int row = how == 2 ? 1 : 0;
            buttons_->add(serial_chk_, row, last, cw, eh, ui::E_);
            buttons_->add(serial_box_, row, last + 1, bw, eh, ui::W_);
            serial_state_ = how;
        };
        RECT rc;
        GetClientRect(hwnd, &rc);
        place(1);
        // the buttons may each give a little; the block gets some 72 % of the window
        if (buttons_->measure().cx - (int)v.size() * buttons_->give * 8 / 10 > rc.right * 72 / 100 - ui::S(16)) place(2);
    } else {
        buttons_->items = v;
        serial_state_ = 0;
    }
}
static Str serial_text(const Str& t) {   // 7 -> 007
    auto n = u::to_int(u::trim(t));
    return n && *n > 0 ? u::fmt("%03d", (int)*n) : Str();
}
bool App::serial_shown() {
    const StrVec c = log_columns();
    return in(c, "stx") || in(c, "srx");
}
int App::serial_next() {
    auto n = u::to_int(u::trim(ui::text(serial_box_)));
    if (!n || *n < 1) n = u::to_int(u::get(settings, "serial_next", "1"));   // emptied: the number that was there
    return n && *n > 0 ? (int)*n : 1;
}
void App::serial_set(int n) {
    n = std::clamp(n, 1, 999999);
    const Str t = u::fmt("%03d", n), had = serial_text(u::get(settings, "serial_next", "1"));
    if (ui::text(serial_box_) != t) ui::set_text(serial_box_, t);
    if (serial_auto() && serial_text(get("stx")) == had) set("stx", t);   // the form shows the number to send
    if (u::get(settings, "serial_next") == std::to_string(n)) return;
    settings["serial_next"] = std::to_string(n);
    log->set_settings({{"serial_next", settings["serial_next"]}});
}
bool App::serial_auto() { return serial_chk_ && serial_shown() && ui::checked(serial_chk_); }
void App::serial_form() {
    if (serial_auto()) set("stx", u::fmt("%03d", serial_next()));
}
bool App::serial_take(Row& q) {
    if (!serial_auto() || !u::trim(u::get(q, "stx")).empty()) return false;
    const int n = serial_next();
    q["stx"] = u::fmt("%03d", n);
    serial_set(n + 1);
    return true;
}
void App::serial_columns() {
    if ((serial_state_ != 0) == serial_shown()) return;
    if (!serial_shown() && ui::checked(serial_chk_) && serial_text(get("stx")) == serial_text(ui::text(serial_box_))) set("stx", "");
    show_buttons();
    serial_form();
    relayout();
    InvalidateRect(hwnd, nullptr, TRUE);
}

void App::voice_keys(bool on) {
    if (!IsWindow(lookup_btn_)) return;
    ui::set_text(lookup_btn_, on ? "Lookup" : "Lookup (F5)");
    ui::set_text(map_btn_, on ? "Map" : "Map (F6)");
    if (!menu_) return;
    for (auto& [id, t, k] : {std::make_tuple((UINT)M_MAP_CUR, Str("Map current contact"), Str("F6")), std::make_tuple((UINT)M_GUIDE, Str("User's Guide"), Str("F1"))})
        ModifyMenuW(menu_, id, MF_BYCOMMAND | MF_STRING, id, u::W(t + "\t" + (on ? "Shift+" : "") + k).c_str());
}

void App::time_click(const Str& key) {
    set(key, u::utc_str("%H:%M"));
    if (key == "time_on" && (ui::checked(realtime_) || u::trim(get("date")).empty())) set("date", u::utc_str("%Y-%m-%d"));
    HWND w = fld[key];
    SendMessageW(w, EM_SETSEL, 0, -1);
}

StrVec App::tab_fields() {   // the boxes of the default form, and the other fields a saved layout can have
    StrVec v = default_tab_order;
    for (auto& k : form_extra_fields()) if (!in(v, k)) v.push_back(k);
    return v;
}
std::pair<StrVec, std::set<Str>> App::tab_order() {
    const StrVec all = tab_fields();
    StrVec order;
    std::set<Str> skip;
    bool ok = true;
    Json o = Json::parse(u::get(settings, "tab_order", "[]"), &ok);
    if (ok) order = o.strings();
    Json s = Json::parse(u::get(settings, "tab_skip", "[]"), &ok);
    if (ok) for (auto& x : s.strings()) skip.insert(x);
    StrVec clean;
    for (auto& k : order) if (in(all, k) && !in(clean, k)) clean.push_back(k);
    for (size_t i = 0; i < all.size(); i++) {
        const Str& k = all[i];
        if (in(clean, k)) continue;
        if (i) {
            auto it = std::find(clean.begin(), clean.end(), all[i - 1]);
            if (it != clean.end()) { clean.insert(it + 1, k); continue; }
        }
        clean.push_back(k);
    }
    std::set<Str> sk;
    for (auto& k : skip) if (in(clean, k)) sk.insert(k);
    return {clean, sk};
}
void App::apply_tab_order() {
    // Date used to come before Time On: move it once in a saved order, later changes by the user stay as they are
    if (u::get(settings, "tab_date_moved") != "1") {
        auto order = tab_order().first;
        auto d = std::find(order.begin(), order.end(), "date");
        if (d != order.end() && d + 1 != order.end() && *(d + 1) == "time_on") std::iter_swap(d, d + 1);
        Settings upd = {{"tab_date_moved", "1"}};
        if (!u::get(settings, "tab_order").empty()) upd["tab_order"] = Json::from(order).dump();
        for (auto& [k, v] : upd) settings[k] = v;
        log->set_settings(upd);
    }
    auto [order, skip] = tab_order();
    order.erase(std::remove_if(order.begin(), order.end(), [this](const Str& k) { return !in(default_tab_order, k); }), order.end());
    tab_seq_.clear();
    for (auto& k : order) if (!skip.count(k)) tab_seq_.push_back(k);
    if (tab_seq_.empty()) tab_seq_ = order;
    tab_all_ = order;
    if (!custom_) return;
    tab_all_ = form_order_;   // a saved layout: left to right, row by row; what is marked Skip is still passed over
    tab_seq_.clear();
    for (auto& k : form_order_) if (!skip.count(k)) tab_seq_.push_back(k);
    if (tab_seq_.empty()) tab_seq_ = form_order_;
}
void App::tab_move(const Str& key, int step) {
    if (key == "call") do_lookup();
    auto& seq = tab_seq_;
    auto it = std::find(seq.begin(), seq.end(), key);
    if (it == seq.end()) {
        const StrVec order = tab_all_;
        auto pos = std::find(order.begin(), order.end(), key) - order.begin();
        Str nxt;
        if (step > 0) {
            for (size_t i = pos + 1; i < order.size(); i++) if (in(seq, order[i])) { nxt = order[i]; break; }
            if (nxt.empty()) nxt = seq.front();
        } else {
            for (long i = (long)pos - 1; i >= 0; i--) if (in(seq, order[i])) { nxt = order[i]; break; }
            if (nxt.empty()) nxt = seq.back();
        }
        focus_field(nxt);
        return;
    }
    long i = it - seq.begin();
    long n = (long)seq.size();
    focus_field(seq[((i + step) % n + n) % n]);
}
void App::focus_field(const Str& key) {
    HWND w = fld[key];
    SetFocus(w);
    if (key != "notes") {
        if (key == "band" || key == "mode" || key == "prop_mode") SendMessageW(w, CB_SETEDITSEL, 0, MAKELPARAM(0, -1));
        else SendMessageW(w, EM_SETSEL, 0, -1);
    }
    if (key == "time_on" && u::get(settings, "tab_sets_time", "0") == "1") time_click("time_on");
}
void App::show_shortcuts() {
    ui::info(this,
             "Enter  -  Log the QSO (any box except Freq and Notes)\n"
             "Ctrl+Enter / Ctrl+S / F12  -  Log the QSO (also works in Notes)\n"
             "Enter (in Freq)  -  Tune the radio to that frequency\n"
             "Esc  -  Clear the form\n"
             "Tab / Shift+Tab  -  Next / previous box (order: Settings > Tab order)\n"
             "Click Time On / Time Off  -  Set it to the current UTC time\n"
             "F1  -  User's Guide\n"
             "F2  -  Focus callsign\n"
             "F5  -  Look up callsign\n"
             "F6  -  Map current contact\n"
             "Double-click log row  -  Edit QSO\n"
             "Delete (in log)  -  Delete selected QSOs\n"
             "Right-click log row  -  More actions",
             "Keyboard shortcuts");
}

// ---------------------------------------------------------------- clock / first run
static Str tz_abbrev() {
    TIME_ZONE_INFORMATION tz;
    DWORD r = GetTimeZoneInformation(&tz);
    std::wstring n = r == TIME_ZONE_ID_DAYLIGHT ? tz.DaylightName : tz.StandardName;
    Str s = u::N(n);
    if (s.empty()) return "Local";
    if (s.size() > 5) {
        Str a;
        for (auto& w : u::split_ws(s)) if (isalpha((unsigned char)w[0])) a += (char)toupper((unsigned char)w[0]);
        s = a;
    }
    return s;
}
void App::tick() {
    u::DT now = u::utc_now(), loc = u::local_now();
    ui::set_text(utc_lbl_, u::strftime_dt(now, "UTC %x  %H:%M:%S"));
    auto clock = [](HWND h, Str zone, const u::DT& t) {   // a narrow window: less space, then no year, so the time always shows
        RECT r;
        GetClientRect(h, &r);
        Str s = zone, wide = zone;
        while (wide.size() < 6) wide += ' ';
        for (const char* f : {" %a %x  %H:%M:%S", " %a %x %H:%M:%S", " %a %X %H:%M:%S", " %H:%M:%S"}) {
            s = wide + u::strftime_dt(t, f);
            wide = zone;
            if (ui::text_w(s, ui::f_mono_big) <= r.right) break;
        }
        ui::set_text(h, s);
    };
    clock(clock_utc_, "UTC", now);
    clock(clock_loc_, tz_abbrev(), loc);
    update_weather();
    if (now.sec == 0 && !several_calls() && !ui::text(dupe_).empty()) update_dupe();   // its hours go on
    // Real-time: Time On and Date stay blank until a callsign is entered and the cursor leaves the Callsign box
    if (ui::checked(realtime_) && u::trim(get("call")).empty()) {
        set("date", "");
        set("time_on", "");
    }
}
// Two rows: temperature, humidity and clouds, then the wind. They are separated by |.
Str App::weather_now() {
    Str a = ui::text(weather_), b = ui::text(wind_);
    if (a.empty() || a.rfind("Weather:", 0) == 0) return "";
    a = u::replace_all(u::replace_all(a, "  Clouds", ", clouds"), "  RH", ", RH");
    if (!b.empty()) a += ", " + u::lower(b.substr(0, 1)) + b.substr(1);
    return a;
}
void App::show_weather(const Str& rows) {
    const size_t bar = rows.find('|');
    ui::set_text(weather_, rows.substr(0, bar));
    ui::set_text(wind_, bar == Str::npos ? "" : rows.substr(bar + 1));
}
// "39°F / 4°C  RH 81%  Clouds 75%" and "Wind S 10, gusting up to 25 mph", from Open-Meteo (free, no key). Only the station's position to 0.1 degree is sent.
void App::update_weather() {
    Str grid = u::get(settings, "my_gridsquare");
    static const Str test = u::env("HAMLOG_WX_TEST");   // testing only: this text, and nothing is asked
    if (!test.empty()) { show_weather(test); return; }
    bool metric = u::get(settings, "units", "mi") == "km";
    double now = u::mono_seconds();
    Str key = grid + (metric ? "|km" : "|mi");
    if (key != wx_key_) {   // first run, or the grid / units setting changed
        wx_key_ = key;
        wx_next_ = wx_time_ = 0;
        show_weather(grid.empty() ? "Weather: set your grid square" : "Weather: loading...");
    }
    if (wx_busy_ || now < wx_next_) return;
    auto at = grid_to_latlon(grid);
    if (!at) return;
    wx_busy_ = true;
    Str url = "https://api.open-meteo.com/v1/forecast?latitude=" + u::fmt("%.1f", at->lat) + "&longitude=" + u::fmt("%.1f", at->lon) +
              "&current=temperature_2m,relative_humidity_2m,cloud_cover,wind_speed_10m,wind_direction_10m,wind_gusts_10m&temperature_unit=celsius&wind_speed_unit=kmh";
    ui::run_bg<Str>(
        [url, metric]() -> Str {
            HttpResult r = http_get(url, 15000);
            if (!r.ok()) return "";
            bool ok = true;
            const Json j = Json::parse(r.body, &ok);
            const Json& c = j["current"];
            if (!ok || c["temperature_2m"].t != Json::Num) return "";
            double t = c["temperature_2m"].num(), w = c["wind_speed_10m"].num() / (metric ? 1 : KM_PER_MI);
            long f = std::lround(t * 9 / 5 + 32), deg_c = std::lround(t), speed = std::lround(w);
            Str s = std::to_string(f) + "\xC2\xB0" "F / " + std::to_string(deg_c) + "\xC2\xB0" "C";
            if (c["relative_humidity_2m"].t == Json::Num) s += "  RH " + std::to_string(std::lround(c["relative_humidity_2m"].num())) + "%";
            if (c["cloud_cover"].t == Json::Num) s += "  Clouds " + std::to_string(std::lround(c["cloud_cover"].num())) + "%";
            s += "|";
            if (c["wind_direction_10m"].t == Json::Num) {
                const char* unit = metric ? " km/h" : " mph";
                long gust = c["wind_gusts_10m"].t == Json::Num ? std::lround(c["wind_gusts_10m"].num() / (metric ? 1 : KM_PER_MI)) : 0;
                bool gusty = gust > speed;
                s += speed < 1 ? Str("Wind calm") : "Wind " + compass(c["wind_direction_10m"].num()) + " " + std::to_string(speed) + (gusty ? "" : unit);
                if (gusty) s += ", gusting up to " + std::to_string(gust) + unit;
            }
            return s;
        },
        [this, key](Str s) {
            wx_busy_ = false;
            double t = u::mono_seconds();
            if (key != wx_key_) return;   // settings changed meanwhile: tick() asks again
            wx_next_ = t + (s.empty() ? 120 : 900);
            if (!s.empty()) {
                wx_time_ = t;
                show_weather(s);
            } else if (!wx_time_ || t - wx_time_ > 3600) {   // never show old readings
                show_weather("Weather: not available");
            }
        },
        [this](const Str&) { wx_busy_ = false; wx_next_ = u::mono_seconds() + 120; });
}
void App::live_upload_changed() {
    bool val = ui::checked(qrz_live_);
    if (val && u::get(settings, "qrz_logbook_key").empty()) {
        ui::info(this, "Enter your QRZ Logbook API key in Settings > Online Data first.");
        ui::set_check(qrz_live_, false);
        open_settings(1);
        return;
    }
    settings["qrz_upload_live"] = val ? "1" : "0";
    log->set_settings({{"qrz_upload_live", settings["qrz_upload_live"]}});
}
void App::first_run_checks() {
    if (u::get(settings, "station_callsign").empty()) {
        ui::info(this, "Welcome to OpenLogBook!\n\nPlease enter your station callsign and grid square in Settings.");
        open_settings(0);
    }
    if (!resolver->loaded()) {
        if (ui::ask(this, "Offline data has not been downloaded yet.\n\nDownload the free offline databases now?\n"
                          " - DXCC country prefixes (small)\n - Canada callsigns (ISED, ~2 MB)\n"
                          " - USA callsigns (FCC ULS, ~190 MB download)\n\nYou can do this later from the Data menu."))
            update_data({"cty", "ised", "fcc"});
    }
}

// ---------------------------------------------------------------- form behaviour
void App::call_changed() {
    Str val = get("call");
    if (!val.empty()) keyer_typed();   // typed, or taken from a spot
    Str up = u::replace_all(u::replace_all(u::upper(val), " ", ""), ";", ",");
    if (up != val) {
        HWND e = fld["call"];
        DWORD s0 = 0, s1 = 0;
        SendMessageW(e, EM_GETSEL, (WPARAM)&s0, (LPARAM)&s1);
        set("call", up);
        SendMessageW(e, EM_SETSEL, std::min<DWORD>(s0, (DWORD)up.size()), std::min<DWORD>(s1, (DWORD)up.size()));
        return;
    }
    if (lookup_timer_) { kill_timer(lookup_timer_); lookup_timer_ = 0; }
    if (up.empty()) { clear_info(); return; }
    if (several_calls()) { show_calls(); return; }
    std::optional<CountryHit> ent;
    if (up.size() >= 2) ent = resolver->resolve(up);
    show_quick(up, ent);
    update_dupe();
    if (u::get(settings, "auto_lookup", "1") == "1" && up.size() >= 3)
        lookup_timer_ = after(900, [this]() { lookup_timer_ = 0; do_lookup(); });
}
void App::call_enter() {
    Str call = u::upper(u::trim(get("call")));
    if (call.empty()) return;
    if (several_calls()) { save_qso(); return; }
    if (lookup_result_ && u::get(*lookup_result_, "call") == call) save_qso();
    else {
        pending_save_ = call;
        do_lookup(true);
        after(6000, [this, call]() { finish_pending_save(call); });
    }
}
void App::finish_pending_save(const Str& call) {
    if (!pending_save_.empty() && pending_save_ == call) {
        pending_save_.clear();
        if (u::upper(u::trim(get("call"))) == call) save_qso();
    }
}
void App::freq_changed() {
    Str b = freq_to_band(get("freq"));
    if (!b.empty() && b != get("band")) {
        set("band", b);
        update_dupe();
    }
}
void App::band_selected() {
    Str b = get("band");
    if (freq_to_band(get("freq")) != b) {
        auto f = band_default_freq(b);
        set("freq", f ? u::fmt("%.3f", *f) : "");
    }
    update_dupe();
}
void App::mode_changed() {
    Str m = u::upper(get("mode"));
    if (m != get("mode")) set("mode", m);
    Str rst = default_rst(m);
    for (auto k : {"rst_sent", "rst_rcvd"}) {
        Str v = get(k);
        if (v.empty() || v == "59" || v == "599" || v == "-10") set(k, rst);
    }
    update_dupe();
}
void App::grid_changed() { if (lookup_result_) render_info(); }
void App::ref_upper(const Str& k) {
    Str v = get(k), nv = refs_norm(v);
    if (nv != v) set(k, nv);
}
// ---------------------------------------------------------------- POTA parks -> grid squares
Str App::first_park(const Str& key) {
    return first_pota_park(get(key));
}
const ParkInfo* App::park_known(const Str& ref) {
    auto it = parks_.find(ref);
    if (it == parks_.end()) return nullptr;
    if (!it->second.first.ok && u::mono_seconds() - it->second.second > 300) return nullptr;   // worth another try
    return &it->second.first;
}
void App::with_park(const Str& ref, std::function<void(const ParkInfo&)> fn) {
    if (auto* p = park_known(ref)) { ParkInfo c = *p; fn(c); return; }
    bool asking = park_wait_.count(ref) > 0;
    park_wait_[ref].push_back(fn);
    if (asking) return;
    auto got = [this, ref](const ParkInfo& p) {
        parks_[ref] = {p, u::mono_seconds()};
        auto fns = std::move(park_wait_[ref]);
        park_wait_.erase(ref);
        for (auto& f : fns) f(p);
    };
    CallbookDB* c = cb.get();
    ui::run_bg<ParkInfo>([c, ref]() { return u::contains(ref, "|") ? named_place(*c, ref) : pota_park(*c, ref); }, got, [got, ref](const Str& e) {
        ParkInfo p;
        p.ref = ref;
        p.error = e;
        got(p);
    });
}
std::vector<std::pair<Str, Str>> App::place_keys() {
    static const std::regex sota("^[A-Z0-9]{1,8}/[A-Z]{2}-\\d{3}$"), wwff("^[A-Z0-9]{1,4}FF-\\d{4}$");
    std::vector<std::pair<Str, Str>> v;
    for (auto& p : u::split(refs_norm(get("pota_ref")), ',', true)) {
        Str r = first_pota_park(p);
        if (!r.empty()) v.push_back({"POTA", r});
    }
    for (auto& p : u::split(refs_norm(get("sota_ref")), ',', true)) if (std::regex_match(p, sota)) v.push_back({"SOTA", "SOTA|" + p});
    for (auto& p : u::split(refs_norm(get("wwff_ref")), ',', true)) if (std::regex_match(p, wwff)) v.push_back({"WWFF", "WWFF|" + p});
    return v;
}
void App::strip_place_note() {
    if (place_note_.empty()) return;
    Str c = get("comment");
    size_t i = c.find(place_note_);
    if (i != Str::npos) {
        size_t n = place_note_.size();
        if (i >= 2 && c.compare(i - 2, 2, "; ") == 0) { i -= 2; n += 2; }
        else if (c.compare(i + n, 2, "; ") == 0) n += 2;
        c.erase(i, n);
        set("comment", c);
    }
    place_note_.clear();
}
// "POTA US-1234 Name, US-5678 Name; SOTA W8M/UP-001 Name; WWFF KFF-1234 Name" after whatever the operator typed. Taken out or changed along with the references;
// if the operator deletes it, it stays deleted.
void App::update_place_note() {
    Str note, last;
    for (auto& [prog, key] : place_keys()) {
        auto* p = park_known(key);
        if (!p) { with_park(key, [this](const ParkInfo&) { update_place_note(); }); continue; }
        Str ref = key.substr(key.find('|') == Str::npos ? 0 : key.find('|') + 1);
        Str item = ref + (p->ok && !p->name.empty() ? " " + p->name : Str());
        note += (note.empty() ? "" : prog == last ? ", " : "; ") + (prog == last ? Str() : prog + " ") + item;
        last = prog;
    }
    if (note == place_note_) return;
    strip_place_note();
    place_note_ = note;
    if (note.empty()) return;
    Str c = u::trim(get("comment"));
    set("comment", c.empty() ? note : c + "; " + note);
}
// Their park sets the contact's Grid, my park sets my grid for this contact. With several parks the first counts.
void App::parks_changed() {
    update_place_note();
    Str their = first_park("pota_ref"), my = first_park("my_pota_ref");
    if (their != their_park_) {
        if (!park_grid_.empty() && get("gridsquare") == park_grid_) {   // park taken out again: back to the looked-up grid
            Str g = lookup_result_ ? u::get(*lookup_result_, "gridsquare") : "";
            set("gridsquare", g);
            if (!g.empty()) autofill_["gridsquare"] = g;
        }
        park_grid_.clear();
        their_park_ = their;
        if (!their.empty()) with_park(their, [this, their](const ParkInfo& p) {
            if (their_park_ != their || first_park("pota_ref") != their) return;
            if (!p.ok) { status(their + ": grid not found - " + p.error); return; }
            park_grid_ = p.grid;
            autofill_.erase("gridsquare");   // a later callsign lookup must not put the home grid back
            set("gridsquare", p.grid);
            status(their + " " + p.name + ": grid " + p.grid);
        });
    }
    if (my != my_park_) {
        my_park_ = my;
        if (my.empty()) { update_activation(); grid_changed(); }
        else with_park(my, [this, my](const ParkInfo& p) {
            if (my_park_ != my) return;
            update_activation();
            grid_changed();
            if (p.ok) status("My park " + my + " " + p.name + ": my grid " + p.grid + " for this contact");
            else status(my + ": grid not found, using my home grid - " + p.error);
        });
    }
}
Str App::my_grid() {
    if (const Str typed = u::trim(get("my_gridsquare")); grid_to_latlon(typed)) return typed;   // its box, when a layout has one
    Str ref = first_park("my_pota_ref");
    if (!ref.empty()) {
        auto it = parks_.find(ref);
        if (it != parks_.end() && it->second.first.ok) return it->second.first.grid;
    }
    return u::get(settings, "my_gridsquare");
}

void App::update_activation() {
    StrVec parks;
    for (auto& p : u::split(u::replace_all(u::upper(get("my_pota_ref")), " ", ""), ',')) if (!p.empty()) parks.push_back(p);
    Str summit = u::upper(u::trim(get("my_sota_ref")));
    if (parks.empty() && summit.empty()) {
        ui::set_text(act_lbl_, "e.g. US-1234,US-5678 (two-fer)   \xC2\xB7   W7W/LC-001   \xC2\xB7   KFF-1234");
        color(act_lbl_, RGB(0x66, 0x66, 0x66));
        return;
    }
    Str today = u::utc_str("%Y%m%d");
    StrVec parts;
    std::map<ActKey, std::vector<Row>> acts;
    if (!parks.empty())
        acts = pota_activations(log->conn.query("SELECT call, band, mode, qso_date, time_on, pota_ref, my_pota_ref FROM qso "
                                                "WHERE qso_date=? AND COALESCE(my_pota_ref,'')<>''", {today}));
    for (auto& p : parks) {
        int n = pota_contacts(acts[{p, today}]);   // the same count as in the export window
        parts.push_back(p + ": " + std::to_string(n) + "/10 " + (n >= 10 ? "\xE2\x9C\x93" : ""));
    }
    if (!summit.empty()) {
        long long n = u::to_int(log->conn.scalar("SELECT COUNT(DISTINCT call) FROM qso WHERE qso_date=? AND my_sota_ref=?",
                                                 {today, summit}, "0")).value_or(0);
        parts.push_back(summit + ": " + std::to_string(n) + "/4 " + (n >= 4 ? "\xE2\x9C\x93" : ""));
    }
    Str at = my_grid();
    if (!first_park("my_pota_ref").empty() && at != u::get(settings, "my_gridsquare")) parts.push_back("My grid " + at);
    ui::set_text(act_lbl_, (docked_ ? Str("Today: ") : Str("Activating today (UTC)  \xE2\x80\x94  ")) + u::join(parts, "   "));
    color(act_lbl_, RGB(0x1b, 0x5e, 0x20));
}

// Not what a callsign lookup fills in, nor the date and time or what belongs to the other station alone.
bool App::may_carry(const Str& k) {
    static const StrVec no = {"call", "date", "time_on", "time_off", "pota_ref", "sota_ref", "wwff_ref", "address", "email"};
    return !in(no, k) && !in(LOOKUP_FILL, k);
}
std::set<Str> App::carry_fields() {
    Str raw = u::get(settings, "carry_fields");
    std::set<Str> out;
    if (!raw.empty()) {
        bool ok = true;
        Json j = Json::parse(raw, &ok);
        if (ok && j.t == Json::Array) {
            for (auto& s : j.strings()) if (may_carry(s)) out.insert(s);
            return out;
        }
    }
    return std::set<Str>(DEFAULT_CARRY.begin(), DEFAULT_CARRY.end());
}
// A Comment carried forward goes without what the program wrote in it for the last station: its tile, and from a saved
// contact also its parks and summits ("POTA US-1234 Name; SOTA W8M/UP-001 Name").
static Str comment_to_carry(const Str& c, bool saved) {
    static const std::regex tile("^Tiles on the Air [A-Z]{2}[0-9]{2}"), place("^(POTA [A-Z0-9]{1,4}-[0-9]{4,5}|SOTA [A-Z0-9]{1,8}/[A-Z]{2}-[0-9]{3}|WWFF [A-Z0-9]{1,4}FF-[0-9]{4})( |,|$)");
    Str out, rest = c;
    bool cut = false;
    for (;;) {
        size_t i = rest.find("; ");
        Str part = rest.substr(0, i);
        if (std::regex_search(part, tile) || (saved && std::regex_search(part, place))) cut = true;
        else out += (out.empty() ? "" : "; ") + part;
        if (i == Str::npos) break;
        rest = rest.substr(i + 2);
    }
    return cut ? out : c;
}
void App::carry_from_log() {
    auto carry = carry_fields();
    for (auto k : {"freq", "band", "mode"}) carry.erase(k);
    for (auto it = carry.begin(); it != carry.end();) it = form_shows(*it) ? std::next(it) : carry.erase(it);
    if (carry.empty()) return;
    auto row = log->conn.one("SELECT * FROM qso ORDER BY qso_date DESC, time_on DESC, id DESC LIMIT 1");
    if (!row) return;
    for (auto& k : carry) {
        if (k == "notes") set("notes", u::get(*row, "notes"));
        else if (fld.count(k) && !u::get(*row, k).empty()) set(k, k == "comment" ? comment_to_carry((*row)[k], true) : (*row)[k]);
    }
}
void App::clear_form() {
    wsjtx_unshow();
    strip_place_note();   // a Comment carried forward goes without the last station's park
    { Str c = get("comment"), k = comment_to_carry(c, false); if (k != c) set("comment", k); }
    auto keep = carry_fields();
    for (auto it = keep.begin(); it != keep.end();)   // nothing is carried forward out of sight; the last band and mode are put back below
        it = form_shows(*it) ? std::next(it) : keep.erase(it);
    auto last = [&](const char* k) { return keep.count(k) || !form_shows(k); };
    std::map<Str, Str> carried;
    for (auto& k : extra_) if (!keep.count(k)) set(k, "");
    for (auto& k : FORM_FIELDS) {
        if (keep.count(k)) carried[k] = get(k);
        else set(k, "");
    }
    {
        std::shared_ptr<Rig> r;
        { std::lock_guard<std::mutex> g(rig_mx_); r = rig_; }
        if (rig_last_ && r) rig_update(rig_last_->first, rig_last_->second);
    }
    their_park_.clear();   // a park carried forward sets the grid again
    park_grid_.clear();
    parks_changed();
    if (get("band").empty() && (last("freq") || last("band"))) {
        set("freq", u::get(settings, "last_freq", "14.074"));
        set("band", u::get(settings, "last_band", "20m"));
    }
    if (get("mode").empty() && last("mode")) set("mode", u::get(settings, "last_mode", "SSB"));
    if (get("tx_pwr").empty() && last("tx_pwr")) set("tx_pwr", u::get(settings, "tx_pwr"));
    Str rst = default_rst(get("mode"));
    for (auto k : {"rst_sent", "rst_rcvd"}) if (!keep.count(k) || get(k).empty()) set(k, rst);
    if (!keep.count("notes")) set("notes", "");
    serial_form();
    if (u::trim(get("n3fjp_initials")).empty()) set("n3fjp_initials", u::upper(u::get(settings, "op_initials")));
    lookup_result_.reset();
    autofill_.clear();
    ui::set_text(dupe_, "");
    peak_po_ = 0;
    last_pw_set_.clear();
    ui::set_text(rp_peak_, "Peak this QSO: --");
    clear_info();
    if (ui::checked(realtime_)) {
        set("date", "");
        set("time_on", "");
    }
    SetFocus(fld["call"]);
    update_activation();
    extra_hints();
}

// ---------------------------------------------------------------- lookup
Row App::lookup_now(const Str& call, StrVec& errors) {
    auto lk = lookup;
    auto q = qrz;   // keep alive
    return lk->lookup(call, u::get(settings, "my_gridsquare"), errors);
}
void App::do_lookup(bool force) {
    if (lookup_timer_) { kill_timer(lookup_timer_); lookup_timer_ = 0; }
    Str call = u::upper(u::trim(get("call")));
    if (call.size() < 3) return;
    if (several_calls()) {   // each looked up in turn, shown as it comes
        show_calls();
        if (force) lookup_calls();
        return;
    }
    if (!force && lookup_result_ && u::get(*lookup_result_, "call") == call) return;
    int seq = ++lookup_seq_;
    Str my_grid = this->my_grid();
    status("Looking up " + call + "...");
    auto lk = lookup;
    auto q = qrz;
    using R = std::pair<Row, StrVec>;
    ui::run_bg<R>(
        [lk, q, call, my_grid]() {
            StrVec errors;
            Row r = lk->lookup(call, my_grid, errors);
            return R{r, errors};
        },
        [this, seq, call](R r) {
            if (seq != lookup_seq_ || u::upper(u::trim(get("call"))) != call) return;
            lookup_result_ = r.first;
            apply_lookup(r.first);
            render_info();
            StrVec srcs;
            for (auto& s : u::split(u::get(r.first, "sources"), ',', true)) if (s != "cty") srcs.push_back(s);
            Str src = srcs.empty() ? "prefix only" : u::join(srcs, ", ");
            status(call + ": " + src + (r.second.empty() ? "" : "   (" + u::join(r.second, "; ") + ")"));
            after(10, [this, call]() { finish_pending_save(call); });
        },
        [this, call](const Str& e) {
            status("Lookup failed: " + e);
            finish_pending_save(call);
        });
}
void App::apply_lookup(const Row& res) {
    StrVec keys = LOOKUP_FILL;
    for (const char* k : {"email", "address"}) if (extra_.count(k) && form_shows(k)) keys.push_back(k);
    const bool other = autofill_call_ != u::get(res, "call");
    autofill_call_ = u::get(res, "call");
    for (auto& k : keys) {
        Str val = u::get(res, k), cur = get(k);
        if (val.empty()) {   // what was looked up for another call (W1ABC before J6/W1ABC) goes
            if (other && !cur.empty() && cur == u::get(autofill_, k)) { set(k, ""); autofill_.erase(k); }
            continue;
        }
        if (cur.empty() || cur == u::get(autofill_, k)) {
            set(k, val);
            autofill_[k] = val;
        }
    }
    update_dupe();
}

// rich text helpers
namespace {
struct Fmt { bool bold = false; COLORREF color = RGB(0x20, 0x20, 0x20); int pt = 10; };
void rich_clear(HWND h) { SetWindowTextW(h, L""); }
void rich_add(HWND h, const Str& text, Fmt f = {}) {
    int len = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, len, len);
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof cf;
    cf.dwMask = CFM_BOLD | CFM_COLOR | CFM_SIZE | CFM_FACE;
    cf.dwEffects = f.bold ? CFE_BOLD : 0;
    cf.crTextColor = ui::ink(f.color);
    cf.yHeight = f.pt * 20;
    lstrcpyW(cf.szFaceName, L"Consolas");
    SendMessageW(h, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    std::wstring w = u::W(text);
    SendMessageW(h, EM_REPLACESEL, FALSE, (LPARAM)w.c_str());
}
const Fmt F_CALL{true, RGB(0x1a, 0x3d, 0x7c), 15}, F_BOLD{true, RGB(0x20, 0x20, 0x20), 10},
    F_NEW{true, RGB(0xc0, 0, 0), 10}, F_DIM{false, RGB(0x77, 0x77, 0x77), 10}, F_NORM{}, F_CALL2{true, RGB(0x1a, 0x3d, 0x7c), 12};
}  // namespace

void App::clear_info() {
    rich_clear(info_);
    rich_add(info_, "Enter a callsign...\n", F_DIM);
    prev_.set_rows({});
}
void App::show_quick(const Str& call, const std::optional<CountryHit>& ent) {
    rich_clear(info_);
    rich_add(info_, call + "\n", F_CALL);
    if (ent) {
        rich_add(info_, ent->country + "  (DXCC " + ent->dxcc + ", " + ent->cont + ")\n");
        rich_add(info_, "CQ " + ent->cqz + "  ITU " + ent->ituz + "\n", F_DIM);
    }
}
bool App::current_location(double& lat, double& lon, Str& quality) {
    Str grid = u::trim(get("gridsquare"));
    Row res = lookup_result_ ? *lookup_result_ : Row{};
    if (!grid.empty() && u::upper(grid) != u::upper(u::get(res, "gridsquare"))) {
        if (auto ll = grid_to_latlon(grid)) { lat = ll->lat; lon = ll->lon; quality = "grid"; return true; }
    }
    if (res.count("lat") && !res["lat"].empty()) {
        auto a = u::to_double(res["lat"]), b = u::to_double(u::get(res, "lon"));
        if (a && b) { lat = *a; lon = *b; quality = u::get(res, "loc_quality"); return true; }
    }
    if (auto ll = grid_to_latlon(grid)) { lat = ll->lat; lon = ll->lon; quality = "grid"; return true; }
    return false;
}
// What is known about one station: name, address, place, distance, whether it is new and whether it was worked before.
void App::station_text(HWND t, const Row& res_in, const Str& call, bool one) {
    Row res = res_in;
    rich_add(t, call + "\n", one ? F_CALL : F_CALL2);
    Str name = u::get(res, "fullname");
    if (name.empty()) name = u::get(res, "name");
    if (!name.empty()) rich_add(t, name + "\n", F_BOLD);
    if (!u::get(res, "address").empty()) rich_add(t, res["address"] + "\n");
    StrVec lp;
    if (!u::get(res, "cnty").empty()) lp.push_back(res["cnty"] + " Co.");
    if (!u::get(res, "country").empty()) lp.push_back(res["country"]);
    if (!lp.empty()) rich_add(t, u::join(lp, ", ") + "\n");
    if (!u::get(res, "license_class").empty())
        rich_add(t, "Class: " + res["license_class"] + (u::get(res, "expires").empty() ? "" : "   Exp: " + res["expires"]) + "\n");
    if (!u::get(res, "dxcc").empty())
        rich_add(t, "DXCC " + res["dxcc"] + "  " + u::get(res, "cont") + "  CQ " + u::get(res, "cqz") + "  ITU " +
                        u::get(res, "ituz") + "\n", F_DIM);
    if (!u::get(res, "gridsquare").empty()) rich_add(t, "Grid: " + res["gridsquare"] + "\n");
    if (auto g = u::to_double(u::get(res, "gmt"))) {
        u::DT lt = u::from_epoch(u::to_epoch(u::utc_now()) + (int64_t)std::lround(*g * 3600));
        rich_add(t, "Local time: ~" + u::strftime_dt(lt, "%H:%M") + " (UTC" + fmt_g(*g) + ", std)\n", F_DIM);
    }
    double la = 0, lo = 0;
    Str q;
    bool have = false;
    if (one) have = current_location(la, lo, q);
    else if (auto g = grid_to_latlon(u::get(res, "gridsquare")); g && u::get(res, "loc_quality") == "grid") { la = g->lat; lo = g->lon; q = "grid"; have = true; }
    else if (auto a = u::to_double(u::get(res, "lat")), o = u::to_double(u::get(res, "lon")); a && o) {
        la = *a; lo = *o; q = u::get(res, "loc_quality"); have = true;
    }
    auto my = grid_to_latlon(my_grid());
    Str units = u::get(settings, "units", "mi");
    if (have && my) {
        PathInfo p = path_info(my->lat, my->lon, la, lo);
        Str approx = q == "grid" ? "" : "  (approx, " + q + ")";
        rich_add(t, "Distance: " + fmt_dist(p.dist_km, units) + approx + "\n", F_BOLD);
        rich_add(t, u::fmt("Beam SP: %.0f\xC2\xB0 %s   LP: %.0f\xC2\xB0 %s\n", p.sp_bearing, compass(p.sp_bearing).c_str(),
                           p.lp_bearing, compass(p.lp_bearing).c_str()), F_BOLD);
    } else if (!my) {
        rich_add(t, "Set your grid in Settings for distance/bearing\n", F_DIM);
    }
    ModePair mp = mode_to_adif(get("mode"));
    WorkedStatus ws = log->worked_status(u::get(res, "dxcc"), get("band"), mp.submode.empty() ? mp.mode : mp.submode);
    if (ws.new_dxcc) rich_add(t, "*** NEW DXCC ENTITY! ***\n", F_NEW);
    else {
        StrVec flags;
        if (ws.new_band) flags.push_back("new band");
        if (ws.new_mode) flags.push_back("new mode");
        if (!flags.empty()) rich_add(t, "New for this country: " + u::join(flags, ", ") + "\n", F_NEW);
    }
    Str date = parse_date(get("date"));
    if (date.empty()) date = u::utc_str("%Y%m%d");
    auto wb = log->conn.one("SELECT COUNT(*) AS n, MAX(qso_date) AS last, COALESCE(SUM(band=? AND mode=? AND qso_date=?),0) AS d FROM qso WHERE call=?",
                            {get("band"), mp.mode, date, call});
    long long worked = wb ? u::to_int(u::get(*wb, "n")).value_or(0) : 0;
    if (worked) rich_add(t, "Worked before: " + std::to_string(worked) + " QSO(s), last " + fmt_date(u::get(*wb, "last")) + "\n", F_BOLD);
    if (!one && wb && u::to_int(u::get(*wb, "d")).value_or(0) > 0) rich_add(t, "DUPE today on this band and mode\n", F_NEW);
    StrVec srcs;
    for (auto& s : u::split(u::get(res, "sources"), ',', true)) if (s != "cty") srcs.push_back(s);
    rich_add(t, "Source: " + (srcs.empty() ? Str("prefix data only") : u::join(srcs, ", ")) + "\n", F_DIM);
}
void App::render_info() {
    Row res = lookup_result_ ? *lookup_result_ : Row{};
    Str call = res.count("call") ? res["call"] : get("call");
    HWND t = info_;
    SendMessageW(t, WM_SETREDRAW, FALSE, 0);
    rich_clear(t);
    station_text(t, res, call, true);
    SendMessageW(t, EM_SETSEL, 0, 0);
    SendMessageW(t, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(t, nullptr, TRUE);
    auto prev = log->previous_qsos(call);
    std::vector<StrVec> rows;
    prev_info_.clear();
    for (size_t i = 0; i < prev.size() && i < 200; i++) {
        auto& p = prev[i];
        Str md = adif_to_display_mode(u::get(p, "mode"), u::get(p, "submode"));
        rows.push_back({fmt_date(u::get(p, "qso_date")), fmt_time(u::get(p, "time_on")), u::get(p, "band"), md, u::get(p, "rst_rcvd")});
        Str d = u::get(p, "qso_date"), tm = u::get(p, "time_on") + "000000";
        std::tm t{};
        long long secs = -1;
        if (d.size() == 8 && u::is_digits(d) && u::is_digits(tm.substr(0, 6))) {
            t.tm_year = std::stoi(d.substr(0, 4)) - 1900; t.tm_mon = std::stoi(d.substr(4, 2)) - 1; t.tm_mday = std::stoi(d.substr(6, 2));
            t.tm_hour = std::stoi(tm.substr(0, 2)); t.tm_min = std::stoi(tm.substr(2, 2)); t.tm_sec = std::stoi(tm.substr(4, 2));
            secs = (long long)_mkgmtime(&t);
        }
        prev_info_.push_back({secs, u::get(p, "band"), md});
    }
    prev_.set_rows(rows);
}
// Previous QSOs: a contact within the last X hours (and on the same band / mode, if ticked) is shown in red.
COLORREF App::prev_row_bg(int row) {
    if (row < 0 || row >= (int)prev_info_.size()) return CLR_DEFAULT;
    double hours = u::to_double(u::get(settings, "dup_hours", "24")).value_or(0);
    auto& p = prev_info_[row];
    if (hours <= 0 || p.t < 0) return CLR_DEFAULT;
    long long now = (long long)time(nullptr);
    if (now - p.t > (long long)(hours * 3600)) return CLR_DEFAULT;
    if (u::get(settings, "dup_band", "1") == "1" && u::upper(p.band) != u::upper(u::trim(get("band")))) return CLR_DEFAULT;
    if (u::get(settings, "dup_mode", "1") == "1" && u::upper(p.mode) != u::upper(u::trim(get("mode")))) return CLR_DEFAULT;
    return RGB(0xD3, 0x2F, 0x2F);
}
void App::update_dupe() {
    if (prev_.hwnd) InvalidateRect(prev_.hwnd, nullptr, FALSE);   // the red rows follow Band and Mode
    Str call = u::upper(u::trim(get("call")));
    if (call.empty()) { ui::set_text(dupe_, ""); return; }
    if (several_calls()) { show_calls(); return; }
    Str date = parse_date(get("date"));
    if (date.empty()) date = u::utc_str("%Y%m%d");   // not stamped yet
    ModePair mp = mode_to_adif(get("mode"));
    auto last = log->conn.one("SELECT COUNT(*) AS n, MAX(time_on) AS t FROM qso WHERE call=? AND band=? AND mode=? AND qso_date=?",
                              {call, get("band"), mp.mode, date});
    if (!last || u::to_int(u::get(*last, "n")).value_or(0) == 0) { ui::set_text(dupe_, ""); return; }
    // the hours since then: up to the time in the form, or up to now while there is none
    auto at = [&](const Str& t) {
        u::DT d;
        d.year = std::stoi(date.substr(0, 4)); d.mon = std::stoi(date.substr(4, 2)); d.day = std::stoi(date.substr(6, 2));
        d.hour = std::stoi(t.substr(0, 2)); d.min = std::stoi(t.substr(2, 2));
        return u::to_epoch(d);
    };
    const Str then = parse_time(u::get(*last, "t")), typed = parse_time(get("time_on"));
    const bool live = ui::checked(realtime_) || typed.empty();
    Str ago;
    if (!then.empty()) {
        const double h = std::fabs((double)((live ? u::to_epoch(u::utc_now()) : at(typed)) - at(then)) / 3600);
        ago = u::fmt(h < 9.95 ? " %.1f hr," : " %.0f hr,", h);
    }
    ui::set_text(dupe_, "DUPE" + ago + " " + get("band"));
}

// ---------------------------------------------------------------- save
bool App::several_calls() { return u::contains(get("call"), ",") || u::contains(get("call"), ";"); }
// Station Information while several callsigns are typed: each with its country and whether it was worked before.
void App::show_calls() {
    lookup_seq_++;   // an answer for the first callsign alone must not fill the boxes
    pending_save_.clear();
    lookup_result_.reset();
    auto filled = autofill_;
    autofill_.clear();
    for (auto& [k, v] : filled) if (!v.empty() && get(k) == v) set(k, "");   // that station's name, town and so on
    render_calls();
    if (calls_timer_) kill_timer(calls_timer_);
    calls_timer_ = 0;
    if (u::get(settings, "auto_lookup", "1") == "1")   // once typing pauses
        calls_timer_ = after(900, [this]() { calls_timer_ = 0; lookup_calls(); });
}
void App::render_calls() {
    StrVec calls = split_calls(get("call"));
    Str date = parse_date(get("date")), band = get("band");
    if (date.empty()) date = u::utc_str("%Y%m%d");
    ModePair mp = mode_to_adif(get("mode"));
    SendMessageW(info_, WM_SETREDRAW, FALSE, 0);
    rich_clear(info_);
    rich_add(info_, std::to_string(calls.size()) + (calls.size() == 1 ? " callsign" : " callsigns") +
                        " - each is looked up and logged as its own contact. Scroll for all of them.\n", F_DIM);
    StrVec dup;
    for (auto& c : calls) {
        rich_add(info_, "\n");
        auto r = log->conn.one("SELECT COUNT(*) AS n, SUM(band=? AND mode=? AND qso_date=?) AS d FROM qso WHERE call=?", {band, mp.mode, date, c});
        long long n = r ? u::to_int(u::get(*r, "n")).value_or(0) : 0;
        bool d = r && u::to_int(u::get(*r, "d")).value_or(0) > 0;
        if (d) dup.push_back(c);
        auto known = calls_res_.find(c);
        if (known != calls_res_.end()) { station_text(info_, known->second, c, false); continue; }
        std::optional<CountryHit> ent;   // not looked up yet: what the prefix says
        if (c.size() >= 2) ent = resolver->resolve(c);
        rich_add(info_, c + "\n", F_CALL2);
        if (ent) rich_add(info_, ent->country + "  (DXCC " + ent->dxcc + ", " + ent->cont + ")\n");
        if (n) rich_add(info_, "Worked before: " + std::to_string(n) + " QSO(s)\n", F_BOLD);
        if (d) rich_add(info_, "DUPE today on this band and mode\n", F_NEW);
        if (calls_busy_.count(c)) rich_add(info_, "Looking up...\n", F_DIM);
    }
    SendMessageW(info_, EM_SETSEL, 0, 0);
    SendMessageW(info_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(info_, nullptr, TRUE);
    prev_info_.clear();
    prev_.set_rows({});
    ui::set_text(dupe_, dup.empty() ? "" : docked_ ? "DUPE today" : "DUPE today: " + u::join(dup, ", "));
}
// Looks up, one after the other, the typed callsigns not looked up yet; each answer shows as soon as it comes.
void App::lookup_calls() {
    StrVec todo;
    for (auto& c : split_calls(get("call")))
        if (c.size() >= 3 && !calls_res_.count(c) && !calls_busy_.count(c)) { todo.push_back(c); calls_busy_.insert(c); }
    if (todo.empty()) return;
    render_calls();   // shows "Looking up..." under each
    if (calls_res_.size() > 200) calls_res_.clear();
    auto lk = lookup;
    auto qz = qrz;   // keep alive
    Str grid = my_grid();
    std::thread([this, lk, qz, grid, todo]() {
        for (auto& c : todo) {
            Row res;
            try {
                StrVec e;
                res = lk->lookup(c, grid, e);
            } catch (...) {}
            ui::post([this, c = c, res]() {
                calls_busy_.erase(c);
                if (res.empty()) return;
                calls_res_[c] = res;
                if (several_calls() && in(split_calls(get("call")), c)) render_calls();
            });
        }
    }).detach();
}
std::optional<Row> App::form_qso(Str& err, const Str& one) {
    auto g = [this](const Str& k) { return u::trim(get(k)); };
    Str call = one.empty() ? u::upper(g("call")) : one;
    if (call.empty()) { err = "Callsign is required."; return std::nullopt; }
    if (one.empty() && !call_valid(call)) {
        if (!ui::ask(this, "'" + call + "' does not look like a valid callsign. Log it anyway?")) return std::nullopt;
    }
    if (g("time_on").empty() && ui::checked(realtime_)) {   // logged straight from the Callsign box
        u::DT now = u::utc_now();
        set("date", u::strftime_dt(now, "%Y-%m-%d"));
        set("time_on", u::strftime_dt(now, "%H:%M"));
    }
    if (!form_shows("date") && g("date").empty()) set("date", u::utc_str("%Y-%m-%d"));   // no box to type them in: now
    if (!form_shows("time_on") && g("time_on").empty()) set("time_on", u::utc_str("%H:%M"));
    Str date = parse_date(g("date"));
    if (date.empty()) { err = "Date must be " + date_hint() + " (UTC)."; return std::nullopt; }
    Str t_on = parse_time(g("time_on"));
    if (t_on.empty()) { err = "Time On must be HH:MM or HH:MM:SS (UTC)."; return std::nullopt; }
    u::DT now = u::utc_now();
    Str t_off, date_off;
    auto dt_of = [](const Str& d, const Str& t) {
        u::DT x;
        x.year = std::stoi(d.substr(0, 4)); x.mon = std::stoi(d.substr(4, 2)); x.day = std::stoi(d.substr(6, 2));
        x.hour = std::stoi(t.substr(0, 2)); x.min = std::stoi(t.substr(2, 2)); x.sec = std::stoi(t.substr(4, 2));
        return x;
    };
    if (!g("time_off").empty()) {
        t_off = parse_time(g("time_off"));
        if (t_off.empty()) { err = "Time Off must be HH:MM (UTC)."; return std::nullopt; }
        if (t_off >= t_on) date_off = date;
        else date_off = u::strftime_dt(u::from_epoch(u::to_epoch(dt_of(date, "000000")) + 86400), "%Y%m%d");
    } else {
        int64_t start = u::to_epoch(dt_of(date, t_on)), n = u::to_epoch(now);
        if (ui::checked(realtime_) || (n - start >= 0 && n - start <= 12 * 3600)) {
            t_off = u::strftime_dt(now, "%H%M%S");
            date_off = u::strftime_dt(now, "%Y%m%d");
        } else {
            t_off = t_on;
            date_off = date;
        }
    }
    Str freq = g("freq");
    if (!freq.empty()) {
        auto f = u::to_double(freq);
        if (!f) { err = "Frequency must be a number in " + freq_unit() + " (e.g. " + freq_text(14.074) + ")."; return std::nullopt; }
        freq = freq_kept(freq);
    }
    Str band = g("band");
    if (band.empty()) band = freq_to_band(freq);
    if (band.empty()) { err = "Enter a frequency or band."; return std::nullopt; }
    ModePair mp = mode_to_adif(g("mode"));
    if (mp.mode.empty()) { err = "Mode is required."; return std::nullopt; }
    Row q = {{"call", call}, {"qso_date", date}, {"time_on", t_on}, {"qso_date_off", date_off}, {"time_off", t_off},
             {"freq", freq}, {"band", band}, {"mode", mp.mode}, {"submode", mp.submode}};
    for (auto k : {"rst_sent", "rst_rcvd", "tx_pwr", "name", "qth", "state", "cnty", "country", "dxcc", "cqz", "ituz", "cont",
                   "pota_ref", "sota_ref", "iota", "qsl_via", "contest_id", "stx_string", "srx_string", "comment", "wwff_ref",
                   "my_pota_ref", "my_sota_ref", "my_wwff_ref", "prop_mode", "sat_name"})
        q[k] = g(k);
    q["n3fjp_initials"] = u::upper(g("n3fjp_initials"));
    for (auto k : {"state", "stx_string", "srx_string", "iota"}) q[k] = u::upper(q[k]);   // also when filled in, not typed
    for (auto k : {"pota_ref", "sota_ref", "wwff_ref", "my_pota_ref", "my_sota_ref", "my_wwff_ref"}) q[k] = refs_norm(q[k]);
    q["srx"] = serial_text(g("srx"));
    q["stx"] = serial_text(g("stx"));
    if (serial_auto() && q["stx"] == serial_text(ui::text(serial_box_))) q["stx"].clear();   // the next number: serial_take gives it
    q["gridsquare"] = g("gridsquare");
    q["notes"] = u::trim(get("notes"));
    Row res = (lookup_result_ && u::get(*lookup_result_, "call") == call) ? *lookup_result_ : Row{};
    for (auto k : {"email", "address"}) if (!u::get(res, k).empty()) q[k] = res[k];
    double la = 0, lo = 0;
    Str qual;
    bool have = (!res.empty() || !q["gridsquare"].empty()) && current_location(la, lo, qual);
    if (have && qual == "grid") { q["lat"] = u::fmt("%.5f", la); q["lon"] = u::fmt("%.5f", lo); }
    auto my = grid_to_latlon(my_grid());
    if (have && my) q["distance"] = u::fmt("%.0f", path_info(my->lat, my->lon, la, lo).dist_km);
    for (auto k : {"station_callsign", "operator", "my_gridsquare", "my_state", "my_cnty", "my_rig", "my_antenna"})
        if (!u::get(settings, k).empty()) q[k] = settings[k];
    if (!my_grid().empty()) q["my_gridsquare"] = my_grid();   // the park's when I am activating one
    q["qrzcom_qso_upload_status"] = "N";
    for (auto& k : extra_) {   // what was typed in the boxes only a layout has goes before what the program would put there
        const Str v = g(k);
        if (!form_shows(k) || v.empty()) continue;
        if (is_date_field(k) && parse_date(v).empty()) { err = form_box_title(k) + " must be a date, " + date_hint() + "."; return std::nullopt; }
        if (is_freq_field(k)) {
            if (!u::to_double(v)) { err = form_box_title(k) + " must be a number."; return std::nullopt; }
            q[k] = freq_kept(v);
        } else q[k] = v;
    }
    if (!u::get(q, "freq_rx").empty() && u::get(q, "band_rx").empty()) q["band_rx"] = freq_to_band(q["freq_rx"]);
    return q;
}
void App::save_qso() {
    // a park typed just before Enter: its grid and name come first (or the news that there are none)
    parks_changed();
    StrVec need = {first_park("pota_ref"), first_park("my_pota_ref")};
    for (auto& pk : place_keys()) need.push_back(pk.second);
    for (auto& ref : need) {
        Str call = u::upper(u::trim(get("call")));
        if (ref.empty() || call.empty() || park_known(ref)) continue;
        if (save_wait_ == call) return;   // already waiting
        save_wait_ = call;
        status("Looking up " + u::replace_all(ref, "|", " ") + "...");
        with_park(ref, [this, call](const ParkInfo&) {
            bool go = save_wait_ == call && u::upper(u::trim(get("call"))) == call;
            save_wait_.clear();
            if (go) save_qso();
        });
        return;
    }
    if (several_calls()) { save_several(); return; }
    Str err;
    auto oq = form_qso(err);
    if (!oq) {
        if (!err.empty()) ui::warn(this, err);
        return;
    }
    Row& q = *oq;
    StrVec w = validate_refs(q);
    if (!w.empty() && !ui::ask(this, u::join(w, "\n") + "\n\nLog anyway?")) return;
    long long dupe = u::to_int(log->conn.scalar("SELECT COUNT(*) FROM qso WHERE call=? AND band=? AND mode=? AND qso_date=?",
                                                {q["call"], q["band"], q["mode"], q["qso_date"]}, "0")).value_or(0);
    Str md = q["submode"].empty() ? q["mode"] : q["submode"];
    if (dupe && !ui::ask(this, q["call"] + " was already worked today on " + q["band"] + " " + md + ".\nLog anyway?")) return;
    add_contact(q);
    Settings upd = {{"last_band", q["band"]}, {"last_mode", get("mode")}, {"last_freq", q["freq"]}};
    for (auto& [k, v] : upd) settings[k] = v;
    log->set_settings(upd);
    status("Logged " + q["call"] + " on " + q["band"] + " " + md + " at " + fmt_time(q["time_on"]) + "Z" +
           (u::get(q, "stx").empty() ? Str() : ", serial sent " + q["stx"]));
    clear_form();
    refresh_log();
    update_activation();
}
long long App::add_contact(Row& q, bool warn) {
    Str ini = u::upper(u::trim(u::get(settings, "op_initials")));
    if (!ini.empty() && u::trim(u::get(q, "n3fjp_initials")).empty()) q["n3fjp_initials"] = ini;
    no_qsl_yet(q);
    const bool serial = serial_take(q);
    long long id = 0;
    try {
        id = last_logged_ = log->add_qso(q);
    } catch (...) {
        if (serial) serial_set(serial_next() - 1);   // not logged: the number is still free
        throw;
    }
    if (log->remote()) {
        if (id > 0) lan::client_note_logged(id);   // the server uploads it to QRZ if it uploads on save
        else {
            update_net_ui();
            if (warn)
                ui::warn(this, "The server cannot be reached, so " + q["call"] + " was saved on this computer for now.\n\n"
                               "It is sent to the server as soon as the server is back (" + std::to_string(lan::pending_count()) +
                               " waiting).");
        }
    } else if (id > 0 && ui::checked(qrz_live_) && !u::get(settings, "qrz_logbook_key").empty()) upload_one(id);
    return id;
}
// Several callsigns: the boxes are read once, so all get the same time, frequency, mode, reports, comment, notes and
// references; then each is looked up in the background and logged as its answer comes. The form is free at once.
void App::save_several() {
    StrVec calls = split_calls(get("call"));
    if (calls.empty()) { ui::warn(this, "Callsign is required."); return; }
    StrVec odd;
    for (auto& c : calls) if (!call_valid(c)) odd.push_back(c);
    if (!odd.empty() && !ui::ask(this, u::join(odd, ", ") + (odd.size() == 1 ? " does not look like a valid callsign." : " do not look like valid callsigns.") +
                                           "\n\nLog all " + std::to_string(calls.size()) + " callsigns anyway?"))
        return;
    show_calls();   // clears what a lookup of the first callsign alone filled in
    Str err;
    auto oq = form_qso(err, calls[0]);
    if (!oq) {
        if (!err.empty()) ui::warn(this, err);
        return;
    }
    Row base = *oq;
    StrVec w = validate_refs(base);
    if (!w.empty() && !ui::ask(this, u::join(w, "\n") + "\n\nLog anyway?")) return;
    Str md = base["submode"].empty() ? base["mode"] : base["submode"];
    StrVec dup, fresh;
    for (auto& c : calls) {
        bool d = u::to_int(log->conn.scalar("SELECT COUNT(*) FROM qso WHERE call=? AND band=? AND mode=? AND qso_date=?",
                                            {c, base["band"], base["mode"], base["qso_date"]}, "0")).value_or(0) > 0;
        (d ? dup : fresh).push_back(c);
    }
    if (!dup.empty() && !ui::ask(this, "Already worked today on " + base["band"] + " " + md + ":\n" + u::join(dup, ", ") + "\n\nLog " +
                                           (dup.size() == 1 ? "it" : "them") + " again?" +
                                           (fresh.empty() ? Str() : "\n\nNo logs only the others: " + u::join(fresh, ", "))))
        calls = fresh;
    if (calls.empty()) return;
    Settings upd = {{"last_band", base["band"]}, {"last_mode", get("mode")}, {"last_freq", base["freq"]}};
    for (auto& [k, v] : upd) settings[k] = v;
    log->set_settings(upd);
    std::vector<std::pair<long long, Str>> jobs;
    for (auto& c : calls) {
        Row q = base;
        q["call"] = c;
        serial_take(q);   // in the order they were typed
        jobs.push_back({next_token_, c});
        waiting_.push_back({next_token_++, q});
    }
    Str grid = my_grid();
    auto lk = lookup;
    auto qz = qrz;   // keep alive
    auto known = calls_res_;   // looked up already while they were typed
    clear_form();
    status("Looking up and logging " + u::join(calls, ", ") + "...");
    std::thread([this, lk, qz, grid, jobs, known]() {
        for (auto& [token, c] : jobs) {
            Row res;
            auto k = known.find(c);
            if (k != known.end()) res = k->second;
            else try {
                StrVec e;
                res = lk->lookup(c, grid, e);
            } catch (...) {}   // logged without details
            ui::post([this, token = token, res]() { log_several(token, res); });
        }
    }).detach();
}
void App::log_several(long long token, const Row& res) {
    auto it = std::find_if(waiting_.begin(), waiting_.end(), [&](const Waiting& x) { return x.token == token; });
    if (it == waiting_.end()) return;   // logged already, when the program was closing
    Row q = it->q;
    waiting_.erase(it);
    fill_from_lookup(q, res);
    if (u::get(q, "country").empty()) {   // no answer: at least the country, from the prefix
        std::vector<Row> v = {q};
        fill_country(v);
        q = v[0];
    }
    long long id = 0;
    try {
        id = add_contact(q, false);
    } catch (std::exception& e) {
        ui::warn(this, q["call"] + " could not be logged: " + e.what());
        return;
    }
    Str md = u::get(q, "submode").empty() ? u::get(q, "mode") : q["submode"];
    status("Logged " + q["call"] + " on " + q["band"] + " " + md + " at " + fmt_time(q["time_on"]) + "Z" +
           (id <= 0 && log->remote() ? "  (kept here until the server is back)" : "") +
           (waiting_.empty() ? Str() : "   " + std::to_string(waiting_.size()) + " more to look up"));
    refresh_log();
    update_activation();
}
// A lookup's answer into a contact: only what is still empty, then the place and the distance.
void App::fill_from_lookup(Row& q, const Row& res) {
    for (auto& k : LOOKUP_FILL) if (u::get(q, k).empty() && !u::get(res, k).empty()) q[k] = u::get(res, k);
    for (auto k : {"email", "address"}) if (u::get(q, k).empty() && !u::get(res, k).empty()) q[k] = u::get(res, k);
    std::optional<LatLon> at;
    if (auto g = grid_to_latlon(u::get(q, "gridsquare"))) at = g;
    else if (auto la = u::to_double(u::get(res, "lat")), lo = u::to_double(u::get(res, "lon")); la && lo) at = LatLon{*la, *lo};
    if (at) {
        const bool middle = u::get(res, "loc_quality") != "grid" && u::get(q, "gridsquare") == u::get(res, "gridsquare");   // of the country
        if (!middle && (u::get(res, "loc_quality") == "grid" || grid_to_latlon(u::get(q, "gridsquare")))) {
            q["lat"] = u::fmt("%.5f", at->lat);
            q["lon"] = u::fmt("%.5f", at->lon);
        }
        if (auto my = grid_to_latlon(u::get(q, "my_gridsquare"))) q["distance"] = u::fmt("%.0f", path_info(my->lat, my->lon, at->lat, at->lon).dist_km);
    }
}

// ---------------------------------------------------------------- log list
std::pair<Str, Params> App::filter_clause() {
    Str f = ui::combo_text(filter_);
    if (!only_name_.empty() && f == only_name_) return {"id IN (SELECT value FROM json_each(?))", {only_ids_}};
    if (f == "Not uploaded to QRZ") return {"COALESCE(qrzcom_qso_upload_status,'') NOT IN ('Y','M')", {}};   // M: on QRZ, and changed here since
    if (f == "Uploaded to QRZ") return {"qrzcom_qso_upload_status IN ('Y','M')", {}};
    if (f == "QSL confirmed") return {"(qsl_rcvd='Y' OR lotw_qsl_rcvd='Y' OR eqsl_qsl_rcvd='Y')", {}};
    if (f == "Not confirmed") return {"NOT (qsl_rcvd='Y' OR lotw_qsl_rcvd='Y' OR eqsl_qsl_rcvd='Y')", {}};
    if (f == "Today (UTC)") return {"qso_date=?", {u::utc_str("%Y%m%d")}};
    if (f == "Today (local time)") {   // local midnight to midnight, as UTC date+time
        const Str day = u::strftime_dt(u::local_now(), "%Y%m%d");
        return {"qso_date || substr(COALESCE(time_on,'') || '000000', 1, 6) >= ? AND qso_date || substr(COALESCE(time_on,'') || '000000', 1, 6) < ?",
                {local_midnight_utc(day), local_midnight_utc(next_day(day))}};
    }
    if (f == "Has notes") return {"COALESCE(notes,'')<>''", {}};
    return {"", {}};
}
void App::list_contacts(const std::vector<long long>& ids, const Str& what) {
    only_ids_ = "[";
    for (auto id : ids) only_ids_ += (only_ids_.size() > 1 ? "," : "") + std::to_string(id);
    only_ids_ += "]";
    only_name_ = "Stats: " + what;
    StrVec v = LOG_FILTERS;
    v.push_back(only_name_);
    ui::set_combo_values(filter_, v);
    ui::set_combo(filter_, only_name_);
    ui::set_text(search_, "");
    refresh_log();
}
void App::refresh_log() {
    auto [where, params] = filter_clause();
    // Settings > Station: "All", or list only the newest so many (the search still looks through the whole log)
    int limit = (int)u::to_int(u::get(settings, "log_limit", "All")).value_or(0);
    if (!only_name_.empty() && ui::combo_text(filter_) == only_name_) limit = 0;   // all the contacts that were asked for
    // only what the list shows: a contact has over 100 fields
    std::set<Str> need = {"id", "time_on"};   // the time settles ties when sorting by date
    for (auto& k : log_keys_) {
        if (k == "date") need.insert("qso_date");
        else if (k == "mode") { need.insert("mode"); need.insert("submode"); }
        else if (k == "comment_notes") { need.insert("comment"); need.insert("notes"); }
        else need.insert(k);
    }
    StrVec cl;
    for (auto& k : need) cl.push_back(sql_quote_ident(k));   // "check" is also a word of SQL
    Str look = ui::text(search_), when;
    if (auto d = date_search(look)) {   // a date or a range of dates
        where += (where.empty() ? "" : " AND ") + ("(" + d->where + ")");
        params.insert(params.end(), d->params.begin(), d->params.end());
        when = ", " + d->text;
        look.clear();
    }
    auto rows = log->search(look, limit, where, params, u::join(cl, ", "));
    auto sel = logv_.selected_ids();
    std::set<long long> keep(sel.begin(), sel.end());
    shown_ids.clear();
    std::vector<StrVec> out;
    out.reserve(rows.size());
    shown_ids.reserve(rows.size());
    Str units = u::get(settings, "units", "mi");
    auto one_line = [](const Str& t) { return u::replace_all(u::replace_all(t, "\r", ""), "\n", " "); };
    for (auto& r : rows) {
        shown_ids.push_back(u::to_int(u::get(r, "id")).value_or(0));
        StrVec line;
        line.reserve(log_keys_.size());
        for (auto& k : log_keys_) {
            if (k == "date") line.push_back(fmt_date(u::get(r, "qso_date")));
            else if (k == "time_on" || k == "time_off") line.push_back(fmt_time(u::get(r, k)));
            else if (k == "freq") line.push_back(fmt_freq(u::get(r, "freq")));
            else if (k == "mode") line.push_back(adif_to_display_mode(u::get(r, "mode"), u::get(r, "submode")));
            else if (k == "distance") {
                auto d = u::to_double(u::get(r, "distance"));
                line.push_back(d ? fmt_dist(*d, units) : Str());
            } else if (k == "notes") line.push_back(one_line(u::get(r, "notes")));
            else if (k == "comment_notes") {
                Str note = u::get(r, "comment");
                if (!u::get(r, "notes").empty()) note = (note.empty() ? "" : note + " | ") + one_line(r["notes"]);
                line.push_back(note);
            } else line.push_back(u::get(r, k));
        }
        line.push_back(u::get(r, "time_on"));   // hidden: see build_log_columns
        out.push_back(std::move(line));
    }
    logv_.set_rows(std::move(out), shown_ids);
    logv_.select_ids(keep);
    fit_log_columns(true);
    long long total = log->count();
    Str more = limit > 0 && (int)rows.size() >= limit ? " (newest " + u::commas(limit) + ")" : "";
    ui::set_text(count_lbl_, when.empty() ? "Showing " + u::commas((long long)rows.size()) + more + " of " + u::commas(total) + " QSOs"
                                          : u::commas((long long)rows.size()) + (rows.size() == 1 ? " QSO" : " QSOs") + more + when);
}
StrVec App::log_columns() {
    StrVec out;
    for (auto& k : u::split(u::get(settings, "log_columns", DEFAULT_LOG_COLUMNS), ','))
        if (log_col(u::trim(k)) && !in(out, u::trim(k))) out.push_back(u::trim(k));
    if (out.empty()) out = u::split(DEFAULT_LOG_COLUMNS, ',');
    return out;
}
void App::build_log_columns() {
    log_keys_ = log_columns();
    StrVec heads;
    std::vector<int> widths;
    for (auto& k : log_keys_) { heads.push_back(log_col(k)->head); widths.push_back(80); }
    logv_.columns(heads, widths);
    logv_.then_by.clear();   // sorting by date goes by date and time, also when the UTC column is hidden
    for (size_t i = 0; i < log_keys_.size(); i++) if (log_keys_[i] == "date") logv_.then_by[(int)i] = (int)log_keys_.size();
    log_w_.clear();   // measured again for the new columns
}
void App::set_log_columns(const Str& v) {
    settings["log_columns"] = v;
    log->set_settings({{"log_columns", v}});
    build_log_columns();
    refresh_log();
    serial_columns();
}
std::vector<long long> App::selected_ids() { return logv_.selected_ids(); }
void App::set_selection(long long id) { logv_.select_ids({id}); }
void App::log_menu(int x, int y) {
    HMENU m = CreatePopupMenu();
    auto add = [m](int id, const char* t) { AppendMenuW(m, MF_STRING, id, u::W(t).c_str()); };
    add(P_EDIT, "Edit QSO...");
    add(P_MAP, "Map");
    add(P_QRZPAGE, "Open on QRZ.com");
    add(P_QSLCARD, "Create QSL card...");
    add(P_SPOT, "Spot this station...");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(P_UP, "Upload to QRZ Logbook");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(P_QSLS, "Mark paper QSL sent");
    add(P_QSLR, "Mark paper QSL received");
    add(P_LOTW, "Mark LoTW confirmed");
    add(P_EQSL, "Mark eQSL confirmed");
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    add(P_EXPORT, "Export selected to ADIF...");
    add(P_DELETE, "Delete");
    int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, hwnd, nullptr);
    DestroyMenu(m);
    switch (id) {
        case P_EDIT: edit_selected(); break;
        case P_MAP: map_log("selected"); break;
        case P_QRZPAGE: {
            auto ids = selected_ids();
            if (!ids.empty()) if (auto q = log->get_qso(ids[0])) u::open_shell("https://www.qrz.com/db/" + base_call(u::get(*q, "call")));
            break;
        }
        case P_QSLCARD: open_qsl_card(this, selected_ids()); break;
        case P_SPOT: open_spot_dialog(this, selected_ids()); break;
        case P_UP: upload_qrz("selected"); break;
        case P_QSLS: mark("qsl_sent", "qslsdate"); break;
        case P_QSLR: mark("qsl_rcvd", "qslrdate"); break;
        case P_LOTW: mark("lotw_qsl_rcvd", ""); break;
        case P_EQSL: mark("eqsl_qsl_rcvd", ""); break;
        case P_EXPORT: export_adif("selected"); break;
        case P_DELETE: delete_selected(); break;
    }
}
void App::mark(const Str& field, const Str& date_field) {
    Str today = u::utc_str("%Y%m%d");
    auto ids = selected_ids();
    if (ids.empty()) return;
    static const std::map<Str, Str> what = {{"qsl_sent", "paper QSL sent"}, {"qsl_rcvd", "paper QSL received"},
                                            {"lotw_qsl_rcvd", "LoTW confirmed"}, {"eqsl_qsl_rcvd", "eQSL confirmed"}};
    undo::save(log->cfg->conn(), *log, "log", "mark " + u::get(what, field, field) + " (" + std::to_string(ids.size()) + ")", ids, false, {field, date_field});
    undo_changed();
    for (auto id : ids) {
        Row upd = {{field, "Y"}};
        if (!date_field.empty()) upd[date_field] = today;
        log->update_qso(id, upd);
    }
    refresh_log();
}
void App::delete_selected() {
    auto ids = selected_ids();
    if (ids.empty()) return;
    if (ui::ask(this, "Delete " + std::to_string(ids.size()) + " QSO(s) from the log?\n\n"
                      "Edit > Undo (Ctrl+Z) brings them back. QSOs already uploaded to QRZ stay there.")) {
        try {
            undo::save(log->cfg->conn(), *log, "log", "delete " + std::to_string(ids.size()) + (ids.size() == 1 ? " contact" : " contacts"), ids, true);
        } catch (std::exception& e) {
            if (!ui::ask(this, Str("The contacts could not be kept for Undo:\n") + e.what() + "\n\nDelete them anyway?")) return;
        }
        log->delete_qsos(ids);
        undo_changed();
        refresh_log();
    }
}
void App::undo() {
    Str what;
    try { what = undo::last(log->cfg->conn(), "log"); } catch (std::exception&) {}
    if (what.empty()) { status("Nothing to undo."); return; }
    std::vector<long long> ids;
    try {
        what = undo::undo_last(log->cfg->conn(), *log, "log", &ids);
    } catch (std::exception& e) {
        ui::error(this, Str("Undo failed: ") + e.what());
        return;
    }
    undo_changed();
    refresh_log();
    logv_.select_ids(std::set<long long>(ids.begin(), ids.end()));
    status("Undone: " + what + " (" + std::to_string(ids.size()) + (ids.size() == 1 ? " contact)" : " contacts)"));
}
void App::undo_changed() {
    Str what;
    try { what = undo::last(log->cfg->conn(), "log"); } catch (std::exception&) {}
    Str t = what.empty() ? "Undo\tCtrl+Z" : "Undo " + what + "\tCtrl+Z";
    ModifyMenuW(menu_, M_UNDO, MF_BYCOMMAND | MF_STRING | (what.empty() ? MF_GRAYED : MF_ENABLED), M_UNDO, u::W(t).c_str());
}
// ---------------------------------------------------------------- WSJT-X / JTDX
void App::wsjtx_apply() {
    bool on = u::get(settings, "wsjtx_enabled") == "1";
    CheckMenuItem(menu_, M_WSJTX, MF_BYCOMMAND | (on ? MF_CHECKED : MF_UNCHECKED));
    Str key = on ? u::get(settings, "wsjtx_addr", "127.0.0.1") + ":" + u::get(settings, "wsjtx_port", "2237") : "";
    static Str running;   // what it listens on now
    if (key == running) return;
    running = key;
    if (!on) { wsjtx::stop(); status("External Logging is off."); return; }
    wsjtx::Hooks h;
    h.state = [this](const Str& e) {
        status(e.empty() ? "External Logging: listening on UDP " + u::get(settings, "wsjtx_addr", "127.0.0.1") + " port " +
                               u::get(settings, "wsjtx_port", "2237") + "."
                         : "External Logging: " + e);
    };
    h.status = [this](const wsjtx::Status& st) {
        if (!st.dx_call.empty()) wsjtx_look(st.dx_call);
        if (u::get(settings, "wsjtx_fill", "1") != "1" || st.dx_call.empty() || st.dx_call == wsjtx_call_) return;
        Str cur = u::upper(u::trim(get("call")));
        if (!cur.empty() && cur != wsjtx_call_) { wsjtx_call_ = st.dx_call; return; }   // you are typing another station
        wsjtx_call_ = st.dx_call;
        if (!wsjtx_shown_.empty()) {   // the last station's place, and the grid that came with it
            wsjtx_unshow();
            set("gridsquare", "");
            autofill_.erase("gridsquare");
        }
        set("call", st.dx_call);
        if (!st.dx_grid.empty() && get("gridsquare").empty()) set("gridsquare", st.dx_grid);
        bool rig;
        { std::lock_guard<std::mutex> g(rig_mx_); rig = (bool)rig_; }
        if (!rig && st.dial_mhz > 0) {   // WSJT-X has the radio: take its frequency and mode
            set("freq", mhz_text(st.dial_mhz));
            freq_changed();
            if (!st.mode.empty()) { set("mode", st.mode); mode_changed(); }
        }
        wsjtx_show(st.dx_call);   // if they are here already
    };
    h.logged = [this](const Row& q, const Str& app) { wsjtx_logged(q, app); };
    wsjtx::start(u::get(settings, "wsjtx_addr", "127.0.0.1"), (int)u::to_int(u::get(settings, "wsjtx_port", "2237")).value_or(2237), h);
}
static const std::map<Str, Str> SPOT_BOX = {{"POTA", "pota_ref"}, {"SOTA", "sota_ref"}, {"WWFF", "wwff_ref"}};
void App::wsjtx_look(const Str& call) {
    if (u::get(settings, "wsjtx_spots") != "1" || base_call(call).size() < 3) return;
    double now = u::mono_seconds();
    for (auto it = wsjtx_spots_.begin(); it != wsjtx_spots_.end();) it = now - it->second.first > 1800 ? wsjtx_spots_.erase(it) : std::next(it);
    if (wsjtx_spots_.count(call)) return;   // asked already; WSJT-X tells its state every few seconds
    wsjtx_spots_[call] = {now, {}};
    using R = std::vector<Spot>;
    ui::run_bg<R>([call]() { R r; fetch_spots_of(call, r); return r; },
        [this, call](R r) {
            auto it = wsjtx_spots_.find(call);
            if (it == wsjtx_spots_.end()) return;
            it->second.second = spots_found(call, r);
            wsjtx_show(call);
        });
}
void App::wsjtx_show(const Str& call) {
    auto it = wsjtx_spots_.find(call);
    if (it == wsjtx_spots_.end() || it->second.second.empty() || wsjtx_shown_ == call) return;
    if (wsjtx_call_ != call || u::upper(u::trim(get("call"))) != call) return;   // the form shows another station
    wsjtx_unshow();
    wsjtx_shown_ = call;
    Str what;
    for (auto& f : it->second.second) {
        what += (what.empty() ? "" : ", ") + f.ref.type + " " + f.ref.refs;
        auto box = SPOT_BOX.find(f.ref.type);
        if (box == SPOT_BOX.end()) {
            Str c = u::trim(get("comment")), t = "Tiles on the Air " + f.ref.refs;
            if (u::contains(c, t)) continue;
            set("comment", (c.empty() ? c : c + "; ") + t);
            wsjtx_put_["tile"] = t;
        } else if (u::trim(get(box->second)).empty()) {   // what you typed stays
            set(box->second, f.ref.refs);
            wsjtx_put_[box->second] = f.ref.refs;
        }
    }
    parks_changed();
    status(call + " is spotted: " + what);
}
void App::wsjtx_unshow() {
    if (wsjtx_shown_.empty()) return;
    wsjtx_shown_.clear();
    Row put = std::move(wsjtx_put_);
    wsjtx_put_.clear();
    for (auto& [k, v] : put) {
        if (k != "tile") { if (get(k) == v) set(k, ""); continue; }
        StrVec keep;
        for (auto& p : u::split(u::replace_all(get("comment"), "; ", "\n"), '\n', true)) if (u::trim(p) != v) keep.push_back(u::trim(p));
        set("comment", u::join(keep, "; "));
    }
    parks_changed();
}
// Boxes that are still empty get the references; Comment gets their names and the tile, Notes a line for each spot. What the
// form shows for this station comes first: a reference you changed or took out there is not put back.
void App::wsjtx_add_spots(Row& q, const std::vector<SpotFound>& found) {
    Str call = u::upper(u::get(q, "call"));
    bool form = !wsjtx_shown_.empty() && wsjtx_shown_ == call && u::upper(u::trim(get("call"))) == call;
    auto add = [&q](const char* k, const Str& s, const char* sep) {
        Str t = u::trim(u::get(q, k));
        if (!u::contains(t, s)) q[k] = t.empty() ? s : t + sep + s;
    };
    for (auto& f : found) {
        auto box = SPOT_BOX.find(f.ref.type);
        if (box == SPOT_BOX.end()) {
            Str t = "Tiles on the Air " + f.ref.refs;
            if (form && !u::contains(get("comment"), t)) continue;
            add("comment", t, "; ");
        } else {
            if (!u::get(q, box->second).empty()) continue;
            Str v = refs_norm(form ? get(box->second) : f.ref.refs);
            if (v.empty()) continue;
            q[box->second] = v;
            bool same = v == refs_norm(f.ref.refs);
            add("comment", f.ref.type + " " + (same && !f.ref.named.empty() ? f.ref.named : u::replace_all(v, ",", ", ")), "; ");
            if (!same) continue;   // yours, not the spot's
        }
        if (u::get(q, "gridsquare").empty() && !f.ref.grid.empty()) q["gridsquare"] = f.ref.grid;
        add("notes", "Spot: " + f.ref.type + " " + f.ref.refs + ", " + u::strftime_dt(u::from_epoch(f.time), "%H:%M") + "Z" + (f.de.empty() ? "" : " by " + f.de), "\n");
    }
}
// Stations of a net into the log. They were heard at their check-in, on the frequency the radio had then.
std::vector<Str> App::add_net_contacts(ui::Window* over, std::vector<Row>& qsos, const StrVec& had) {
    std::vector<Str> done;
    StrVec lines;
    int dupes = 0;
    for (auto& q : qsos) {
        if (u::get(q, "freq").empty()) for (auto k : {"freq", "band"}) if (u::get(q, k).empty()) q[k] = get(k);
        if (u::get(q, "mode").empty()) q["mode"] = get("mode");
        if (!u::get(q, "freq").empty()) { q["freq"] = freq_kept(q["freq"]); const Str b = freq_to_band(q["freq"]); if (!b.empty()) q["band"] = b; }
        const Str shown = u::get(q, "mode");
        const ModePair mp = mode_to_adif(shown);
        q["mode"] = mp.mode;
        q["submode"] = mp.submode;
        if (q["band"].empty() || mp.mode.empty()) {
            ui::warn(over, "Enter a frequency in an amateur band and a mode at the top of Net Logs, then try again.");
            return done;
        }
        q["rst_sent"] = q["rst_rcvd"] = default_rst(shown);
        const bool dupe = log->conn.scalar("SELECT COUNT(*) FROM qso WHERE call=? AND band=? AND mode=? AND qso_date=?", {q["call"], q["band"], q["mode"], q["qso_date"]}, "0") != "0";
        dupes += dupe;
        if (lines.size() < 12) lines.push_back(q["call"] + "   " + fmt_date(q["qso_date"]) + " " + fmt_time(q["time_on"]) + "Z   " +
                                               (q["freq"].empty() ? q["band"] : freq_text(u::to_double(q["freq"]).value_or(0)) + " " + freq_unit()) + " " + shown + (dupe ? "   DUPE" : ""));
    }
    if (qsos.size() > lines.size()) lines.push_back("and " + std::to_string(qsos.size() - lines.size()) + " more");
    const bool sends = !log->remote() && ui::checked(qrz_live_) && !u::get(settings, "qrz_logbook_key").empty();
    if (!ui::ask(over, "Add " + (qsos.size() == 1 ? Str("this contact") : "these " + std::to_string(qsos.size()) + " contacts") + " to your main log?\n\n" + u::join(lines, "\n") +
                           (dupes ? "\n\nDUPE: worked that day on that band and mode already." : "") +
                           (had.empty() ? "" : "\n\nLeft out, in the log already: " + u::join(had, ", ")) + (sends ? "\n\nAlso send to QRZ is ticked, so they go to QRZ too." : "")))
        return done;
    for (auto& q : qsos) {
        const Str id = u::get(q, "net_id");
        q.erase("net_id");
        for (auto k : {"station_callsign", "operator", "my_gridsquare", "my_state", "my_cnty", "my_rig", "my_antenna"})
            if (!u::get(settings, k).empty()) q[k] = settings[k];
        if (!get("tx_pwr").empty()) q["tx_pwr"] = get("tx_pwr");
        q["qrzcom_qso_upload_status"] = "N";
        if (auto a = grid_to_latlon(u::get(q, "gridsquare")), m = grid_to_latlon(u::get(q, "my_gridsquare")); a && m)
            q["distance"] = u::fmt("%.0f", path_info(m->lat, m->lon, a->lat, a->lon).dist_km);
        try { add_contact(q, false); }
        catch (std::exception& e) { ui::warn(over, q["call"] + " could not be logged: " + e.what()); break; }
        done.push_back(id);
    }
    refresh_log();
    update_activation();
    status(std::to_string(done.size()) + (done.size() == 1 ? " contact" : " contacts") + " added from Net Logs");
    return done;
}
void App::wsjtx_logged(Row q, const Str& app) {
    Str call = u::upper(u::get(q, "call"));
    Str from = app.empty() ? "WSJT-X" : app;
    if (call.empty() || u::get(q, "qso_date").size() != 8 || u::get(q, "time_on").size() < 4) return;
    // the same contact comes as "QSO logged" and as "Logged ADIF": take it once
    double now = u::mono_seconds();
    for (auto it = wsjtx_seen_.begin(); it != wsjtx_seen_.end();) it = now - it->second > 600 ? wsjtx_seen_.erase(it) : std::next(it);
    Str key = call + "|" + q["qso_date"] + "|" + q["time_on"].substr(0, 4);
    if (wsjtx_seen_.count(key)) return;
    wsjtx_seen_[key] = now;
    if (q["band"].empty()) q["band"] = freq_to_band(u::get(q, "freq"));
    if (auto f = u::to_double(u::get(q, "freq"))) q["freq"] = mhz_text(*f);   // as the program sent it, to the hertz, however it is shown
    // already in the log (logged by hand, or by another program into this log)? within two minutes, same band and mode
    {
        auto t = parse_time(q["time_on"]);
        int64_t at = 0;
        if (!t.empty()) {
            u::DT d;
            d.year = std::stoi(q["qso_date"].substr(0, 4)); d.mon = std::stoi(q["qso_date"].substr(4, 2)); d.day = std::stoi(q["qso_date"].substr(6, 2));
            d.hour = std::stoi(t.substr(0, 2)); d.min = std::stoi(t.substr(2, 2));
            at = u::to_epoch(d);
        }
        for (auto& r : log->conn.query("SELECT id, qso_date, time_on, freq FROM qso WHERE call=? AND band=? AND mode=? AND qso_date=?",
                                       {call, q["band"], q["mode"], q["qso_date"]})) {
            Str rt = parse_time(r["time_on"]);
            if (rt.empty() || !at) continue;
            u::DT d;
            d.year = std::stoi(r["qso_date"].substr(0, 4)); d.mon = std::stoi(r["qso_date"].substr(4, 2)); d.day = std::stoi(r["qso_date"].substr(6, 2));
            d.hour = std::stoi(rt.substr(0, 2)); d.min = std::stoi(rt.substr(2, 2));
            if (std::llabs(u::to_epoch(d) - at) <= 120) {
                // up to 2.1.13 its frequency was rounded: sent again, the contact gets the digits it lost
                const auto had = u::to_double(r["freq"]), full = u::to_double(u::get(q, "freq"));
                const size_t dot = r["freq"].find('.'), places = dot == Str::npos ? 0 : r["freq"].size() - dot - 1;
                if (had && full && places < 6 && mhz_text(*had) != mhz_text(*full) && mhz_text(*had) == mhz_text(u::to_double(u::fmt("%.*f", (int)std::max<size_t>(places, 3), *full)).value_or(0))) {
                    try { log->update_qso(u::to_int(r["id"]).value_or(0), {{"freq", q["freq"]}}); }
                    catch (std::exception& e) { status(from + ": the frequency of " + call + " could not be corrected: " + e.what()); return; }
                    status(from + ": " + call + " was in the log already. Its frequency is now " + mhz_text(*full) + " MHz.");
                    refresh_log();
                    return;
                }
                status(from + ": " + call + " is already in the log.");
                return;
            }
        }
    }
    // this station's details: my settings, my park (from the form), the operator
    for (auto k : {"station_callsign", "operator", "my_gridsquare", "my_state", "my_cnty", "my_rig", "my_antenna"})
        if (u::get(q, k).empty() && !u::get(settings, k).empty()) q[k] = settings[k];
    if (!my_grid().empty()) q["my_gridsquare"] = my_grid();
    for (auto k : {"my_pota_ref", "my_sota_ref", "my_wwff_ref"}) if (u::get(q, k).empty() && !get(k).empty()) q[k] = refs_norm(get(k));
    if (u::get(q, "tx_pwr").empty() && !get("tx_pwr").empty()) q["tx_pwr"] = get("tx_pwr");
    Str ini = u::upper(u::trim(get("n3fjp_initials")));
    if (ini.empty()) ini = u::upper(u::trim(u::get(settings, "op_initials")));
    if (!ini.empty()) q["n3fjp_initials"] = ini;
    status(from + ": looking up " + call + "...");
    auto lk = lookup;
    Str grid = my_grid();
    bool spots = u::get(settings, "wsjtx_spots") == "1";
    std::vector<SpotFound> found;   // from when the station was picked; else ask now
    if (auto it = wsjtx_spots_.find(call); spots && it != wsjtx_spots_.end()) found = it->second.second;
    bool ask = spots && found.empty();
    struct Got { Row res; std::vector<Spot> spots; bool no_answer = false; };
    ui::run_bg<Got>([lk, call, grid, ask]() { StrVec e; Got g; g.res = lk->lookup(call, grid, e); if (ask) g.no_answer = !fetch_spots_of(call, g.spots); return g; },
        [this, q, from, call, spots, found, ask](Got got) mutable {
            if (ask) found = spots_found(call, got.spots);
            if (spots) wsjtx_add_spots(q, found);
            fill_from_lookup(q, got.res);
            long long id = 0;
            bool serial = false;
            no_qsl_yet(q);
            try {
                serial = serial_take(q);
                id = last_logged_ = log->add_qso(q);
            } catch (std::exception& e) {
                if (serial) serial_set(serial_next() - 1);
                status(from + ": " + q["call"] + " could not be logged: " + e.what());
                return;
            }
            if (log->remote() && id > 0) lan::client_note_logged(id);
            Str md = u::get(q, "submode").empty() ? u::get(q, "mode") : q["submode"];
            status("Logged from " + from + ": " + q["call"] + " on " + q["band"] + " " + md + " at " + fmt_time(q["time_on"]) + "Z" + (got.no_answer ? " (its spots could not be checked)" : ""));
            wsjtx_spots_.erase(call);   // asked anew if it is picked again
            if (id > 0 && !log->remote() && ui::checked(qrz_live_) && !u::get(settings, "qrz_logbook_key").empty()) upload_one(id);
            if (u::upper(u::trim(get("call"))) == q["call"]) clear_form();   // the form was showing this station
            wsjtx_call_.clear();
            refresh_log();
            update_activation();
        });
}

void App::set_lookup_methods(const Str& v) {
    settings["lookup_methods"] = v;
    log->set_settings({{"lookup_methods", v}});
    configure_qrz();
    if (lookup_result_) do_lookup(true);
}
void App::edit_selected() {
    auto ids = selected_ids();
    if (!ids.empty()) open_qso_editor(this, ids[0]);
}
std::vector<Row> App::qsos_for(const Str& which) {
    std::vector<Row> out;
    if (which == "selected") {
        for (auto id : selected_ids()) if (auto q = log->get_qso(id)) out.push_back(*q);
    } else if (which == "shown") {
        for (auto id : shown_ids) if (auto q = log->get_qso(id)) out.push_back(*q);
    } else out = log->conn.query("SELECT * FROM qso ORDER BY qso_date, time_on");
    return out;
}

// ---------------------------------------------------------------- QRZ
void App::configure_qrz() {
    auto& s = settings;
    if (!u::get(s, "qrz_user").empty() && !u::get(s, "qrz_password").empty())
        qrz = std::make_shared<QRZLookup>(s["qrz_user"], s["qrz_password"]);
    else qrz.reset();
    if (!u::get(s, "hamqth_user").empty() && !u::get(s, "hamqth_password").empty())
        hamqth = std::make_shared<HamQTHLookup>(s["hamqth_user"], s["hamqth_password"]);
    else hamqth.reset();
    // Your log: the newest details from earlier contacts (the grid only from the same call, not a portable one)
    LogDB* lg = log.get();
    LogLookupFn from_log = [lg](const Str& call) -> std::optional<Row> {
        auto c = lg->new_connection();
        auto rows = c->query("SELECT call, name, qth, state, cnty, gridsquare, country, dxcc, cqz, ituz, cont, iota, qsl_via, email "
                             "FROM qso WHERE call IN (?, ?) ORDER BY qso_date DESC, time_on DESC LIMIT 25", {call, base_call(call)});
        if (rows.empty()) return std::nullopt;
        Row out;
        for (auto& r : rows)
            for (auto& [k, v] : r) {
                if (k == "call" || v.empty() || !out[k].empty()) continue;
                if (k == "gridsquare" && r["call"] != call) continue;
                out[k] = v;
            }
        return out;
    };
    lookup = std::make_shared<Lookup>(*cb, resolver.get(), qrz, hamqth, s, from_log);
}
void App::open_qrz_page() {
    Str call = u::trim(get("call"));
    if (!call.empty()) u::open_shell("https://www.qrz.com/db/" + base_call(call));
}
void App::test_qrz() {
    Settings s = settings;
    status("Testing QRZ...");
    ui::run_bg<Str>(
        [s]() {
            StrVec out;
            if (!u::get(s, "qrz_user").empty()) {
                try {
                    Row info = QRZLookup(u::get(s, "qrz_user"), u::get(s, "qrz_password")).login();
                    Str sub = u::get(info, "SubExp");
                    out.push_back("XML lookup: OK (subscription: " + (sub.empty() ? Str("none - limited data") : sub) + ")");
                } catch (std::exception& e) { out.push_back(Str("XML lookup: FAILED - ") + e.what()); }
            } else out.push_back("XML lookup: no username set");
            if (!u::get(s, "qrz_logbook_key").empty()) {
                try {
                    auto st = QRZLogbook(u::get(s, "qrz_logbook_key")).status();
                    out.push_back("Logbook: OK - " + u::get(st, "CALLSIGN") + " " + u::get(st, "COUNT") + " QSOs on QRZ");
                } catch (std::exception& e) { out.push_back(Str("Logbook: FAILED - ") + e.what()); }
            } else out.push_back("Logbook: no API key set");
            return u::join(out, "\n");
        },
        [this](Str r) { status("QRZ test done"); ui::info(this, r, "QRZ"); });
}
void App::upload_one(long long id) {
    Str key = u::get(settings, "qrz_logbook_key");
    auto oq = log->get_qso(id);
    if (!oq) return;
    Row q = *oq;
    using R = std::pair<Str, Str>;
    ui::run_bg<R>([key, q]() { return QRZLogbook(key).upload(q); },
                  [this, id, q](R r) {
                      if (r.first == "OK" || r.first == "DUPE") {
                          log->update_qso(id, {{"qrzcom_qso_upload_status", "Y"}, {"qrz_logid", r.second},
                                               {"qrzcom_qso_upload_date", u::utc_str("%Y%m%d")}});
                          status(u::get(q, "call") + " uploaded to QRZ Logbook" + (r.first == "DUPE" ? " (already there)" : ""));
                      } else status("QRZ upload of " + u::get(q, "call") + " failed: " + r.second);
                      refresh_log();
                  },
                  [this, q](const Str& e) {
                      status("QRZ upload of " + u::get(q, "call") + " failed: " + e + " (will stay 'not uploaded')");
                  });
}
// A contact goes to QRZ once. One that is there already is never sent again, also not after a change.
void App::upload_qrz(const Str& which, std::vector<long long> ids) {
    if (log->remote()) {
        ui::info(this, "This computer uses the log on " + lan::client_server() + ". QRZ uploads are done there: the server uploads "
                       "contacts logged here when its \"Also send to QRZ\" box is ticked, and its Online Logs menu uploads the rest.");
        return;
    }
    Str key = u::get(settings, "qrz_logbook_key");
    if (key.empty()) {
        ui::info(this, "Enter your QRZ Logbook API key in Settings > Online Data.\n\nFind it on QRZ.com: Logbook > Settings > API.");
        open_settings(1);
        return;
    }
    if (ids.empty()) {
        if (which == "selected") {
            ids = selected_ids();
            if (ids.empty()) { ui::info(this, "Select one or more QSOs in the log first."); return; }
        } else {
            for (auto& r : log->conn.query("SELECT id FROM qso WHERE COALESCE(qrzcom_qso_upload_status,'') NOT IN ('Y','M') "
                                           "ORDER BY qso_date, time_on"))
                ids.push_back(u::to_int(r["id"]).value_or(0));
            if (ids.empty()) { ui::info(this, "All QSOs have already been uploaded to QRZ."); return; }
        }
    }
    auto there = [](const Str& status) { return status == "Y" || status == "M"; };
    const size_t all = ids.size();
    ids.erase(std::remove_if(ids.begin(), ids.end(), [&](long long id) {
        auto q = log->get_qso(id);
        return !q || there(u::get(*q, "qrzcom_qso_upload_status"));
    }), ids.end());
    const size_t left_out = all - ids.size();
    if (ids.empty()) {
        ui::info(this, Str(all == 1 ? "This contact is" : "These contacts are") + " on QRZ already. A contact is sent to QRZ only once. Make corrections on QRZ.com.");
        return;
    }
    if (!ui::ask(this, "Upload " + std::to_string(ids.size()) + " QSO(s) to your QRZ Logbook?" +
                           (left_out ? "\n\n" + std::to_string(left_out) + " of the selected contacts are on QRZ already and are left out." : "")))
        return;
    auto* dlg = new ui::ProgressDialog(this, "Uploading to QRZ Logbook");
    struct R { int ok = 0, dup = 0, fail = 0; StrVec errors; };
    LogDB* lg = log.get();
    ui::run_bg<R>(
        [dlg, ids, key, there, lg]() {
            auto conn = lg->new_connection();
            QRZLogbook book(key);
            R r;
            int n = 0;
            for (auto id : ids) {
                n++;
                if (dlg->cancel) break;
                auto oq = conn->one("SELECT * FROM qso WHERE id=?", {id});
                if (!oq) continue;
                Row q = *oq;
                if (there(u::get(q, "qrzcom_qso_upload_status"))) continue;   // sent meanwhile
                std::pair<Str, Str> res;
                try { res = book.upload(q); } catch (std::exception& e) { res = {"FAIL", e.what()}; }
                if (res.first == "OK" || res.first == "DUPE") {
                    conn->run("UPDATE qso SET qrzcom_qso_upload_status='Y', qrz_logid=?, qrzcom_qso_upload_date=? WHERE id=?",
                              {res.second.empty() ? u::get(q, "qrz_logid") : res.second, u::utc_str("%Y%m%d"), id});
                    if (res.first == "OK") r.ok++; else r.dup++;
                } else {
                    r.fail++;
                    r.errors.push_back(u::get(q, "call") + " " + fmt_date(u::get(q, "qso_date")) + ": " + res.second);
                    if (u::icontains(res.second, "invalid") && u::icontains(res.second, "key")) break;
                }
                int total = (int)ids.size();
                Str call = u::get(q, "call");
                ui::post([dlg, n, total, call]() {
                    dlg->set_progress(n, total);
                    dlg->set_status("Uploaded " + std::to_string(n) + " of " + std::to_string(total) + " - " + call);
                });
                Sleep(50);
            }
            return r;
        },
        [this, dlg](R r) {
            dlg->finish();
            Str msg = "Uploaded: " + std::to_string(r.ok) + "\nAlready on QRZ: " + std::to_string(r.dup) +
                      "\nFailed: " + std::to_string(r.fail);
            if (!r.errors.empty()) {
                StrVec e(r.errors.begin(), r.errors.begin() + std::min<size_t>(15, r.errors.size()));
                msg += "\n\n" + u::join(e, "\n");
            }
            ui::info(this, msg, "QRZ Logbook upload");
            refresh_log();
        },
        [this, dlg](const Str& e) {
            dlg->finish();
            ui::error(this, "Upload failed: " + e);
            refresh_log();
        });
}
void App::fill_country(std::vector<Row>& qsos) {
    auto my = grid_to_latlon(u::get(settings, "my_gridsquare"));
    for (auto& q : qsos) {
        if (u::get(q, "dxcc").empty() || u::get(q, "country").empty()) {
            if (auto e = resolver->resolve(u::get(q, "call"))) {
                if (u::get(q, "country").empty()) q["country"] = e->country;
                if (u::get(q, "dxcc").empty()) q["dxcc"] = e->dxcc;
                if (u::get(q, "cont").empty()) q["cont"] = e->cont;
                if (u::get(q, "cqz").empty()) q["cqz"] = e->cqz;
                if (u::get(q, "ituz").empty()) q["ituz"] = e->ituz;
            }
        }
        if (my && u::get(q, "distance").empty()) {
            std::optional<LatLon> ll;
            auto a = u::to_double(u::get(q, "lat")), b = u::to_double(u::get(q, "lon"));
            if (a && b) ll = LatLon{*a, *b};
            else ll = grid_to_latlon(u::get(q, "gridsquare"));
            if (ll) q["distance"] = u::fmt("%.0f", path_info(my->lat, my->lon, ll->lat, ll->lon).dist_km);
        }
    }
}
void App::import_qrz_logbook() {
    Str key = u::get(settings, "qrz_logbook_key");
    if (key.empty()) {
        ui::info(this, "Enter your QRZ Logbook API key in Settings > Online Data first.");
        open_settings(1);
        return;
    }
    if (!ui::ask(this, "Download all QSOs from your QRZ Logbook and add any that are not already in this log?\n\n"
                       "(Duplicates are skipped and matched to their QRZ records.)"))
        return;
    auto* dlg = new ui::ProgressDialog(this, "Importing QRZ Logbook", false);
    struct R { size_t total; ImportResult ir; };
    ui::run_bg<R>(
        [this, dlg, key]() {
            QRZLogbook book(key);
            ui::post([dlg]() { dlg->set_status("Downloading from QRZ Logbook..."); });
            auto qsos = book.fetch_all([dlg](int n) {
                ui::post([dlg, n]() { dlg->set_status("Downloaded " + u::commas(n) + " QSOs..."); });
            });
            fill_country(qsos);
            size_t total = qsos.size();
            ui::post([dlg, total]() { dlg->set_status("Merging " + u::commas((long long)total) + " QSOs into the log..."); });
            return R{total, import_qsos(*log, qsos)};
        },
        [this, dlg](R r) {
            dlg->finish();
            ui::info(this, "QSOs on QRZ: " + u::commas((long long)r.total) + "\nAdded to log: " + u::commas(r.ir.added) +
                               "\nAlready in log: " + u::commas(r.ir.dupes) +
                               (r.ir.invalid ? "\nSkipped (invalid): " + u::commas(r.ir.invalid) : ""),
                     "QRZ Logbook import");
            refresh_log();
        },
        [this, dlg](const Str& e) { dlg->finish(); ui::error(this, "QRZ import failed: " + e); });
}

// ---------------------------------------------------------------- import / export
void App::import_adif() {
    Str path = ui::open_file(this, "Import ADIF", "ADIF files|*.adi;*.adif|All files|*.*");
    if (path.empty()) return;
    std::vector<AdifRecord> raw;
    try {
        SetCursor(LoadCursor(nullptr, IDC_WAIT));
        raw = read_adif_raw(path);
    } catch (std::exception& e) {
        ui::error(this, "Could not read " + path + ":\n" + e.what());
        return;
    }
    if (raw.empty()) { ui::info(this, "No QSO records found in that file."); return; }
    auto unknown = unknown_fields(raw);
    std::map<Str, Str> saved;
    bool ok = true;
    Json j = Json::parse(u::get(settings, "import_field_map", "{}"), &ok);
    if (ok && j.t == Json::Object) for (auto& [k, v] : j.o) saved[k] = v.str();
    auto res = run_field_map(this, u::basename(path), (int)raw.size(), unknown, saved);
    if (!res) return;
    for (auto& [k, v] : res->mapping) saved[k] = v;
    Json out = Json::object();
    for (auto& [k, v] : saved) out[k] = Json(v);
    settings["import_field_map"] = out.dump();
    log->set_settings({{"import_field_map", settings["import_field_map"]}});
    auto* dlg = new ui::ProgressDialog(this, "Importing ADIF", false);
    auto mapping = res->mapping;
    bool skip = res->skip, fill = res->skip && res->fill;
    struct R { size_t total; ImportResult ir; };
    ui::run_bg<R>(
        [this, dlg, raw, mapping, skip, fill]() {
            auto qsos = apply_field_map(raw, mapping);
            size_t n = qsos.size();
            ui::post([dlg, n]() { dlg->set_status("Read " + u::commas((long long)n) + " records, importing..."); });
            fill_country(qsos);
            auto ir = import_qsos(*log, qsos, skip, {}, [dlg](int d, int t) {
                ui::post([dlg, d, t]() { dlg->set_progress(d, t); });
            }, fill);
            return R{n, ir};
        },
        [this, dlg, fill](R r) {
            dlg->finish();
            ui::info(this, "Records in file: " + u::commas((long long)r.total) + "\nImported: " + u::commas(r.ir.added) +
                               "\nAlready in log: " + u::commas(r.ir.dupes) +
                               (fill && r.ir.dupes ? " (blank fields filled in)" : "") +
                               "\nInvalid (no call/date): " + u::commas(r.ir.invalid),
                     "ADIF import");
            refresh_log();
        },
        [this, dlg](const Str& e) { dlg->finish(); ui::error(this, "ADIF import failed: " + e); });
}
void App::export_adif(const Str& which) {
    auto qsos = qsos_for(which);
    if (qsos.empty()) { ui::info(this, "No QSOs to export."); return; }
    Str call = u::get(settings, "station_callsign");
    Str name = u::replace_all((call.empty() ? Str("openlogbook") : call) + "_" + u::utc_str("%Y%m%d") + ".adi", "/", "-");
    Str path = ui::save_file(this, "Export ADIF", "ADIF|*.adi", ".adi", name);
    if (path.empty()) return;
    std::stable_sort(qsos.begin(), qsos.end(), [](const Row& a, const Row& b) {
        return std::make_pair(u::get(a, "qso_date"), u::get(a, "time_on")) < std::make_pair(u::get(b, "qso_date"), u::get(b, "time_on"));
    });
    int n = ::export_adif(qsos, path);
    status("Exported " + u::commas(n) + " QSOs to " + path);
}
void App::export_csv() {
    Str path = ui::save_file(this, "Export CSV", "CSV|*.csv", ".csv");
    if (path.empty()) return;
    auto rows = qsos_for("all");
    Str out = "\xEF\xBB\xBF";
    StrVec head = {"ID"};
    for (auto& f : QSO_FIELDS) head.push_back(field_label(f.col, f.label));
    for (size_t i = 0; i < head.size(); i++) out += (i ? "," : "") + u::csv_escape(head[i]);
    out += "\r\n";
    for (auto& r : rows) {
        out += u::csv_escape(u::get(r, "id"));
        for (auto& f : QSO_FIELDS) out += "," + u::csv_escape(is_freq_field(f.col) ? freq_plain(u::get(r, f.col)) : field_shown(f.col, u::get(r, f.col)));
        out += "\r\n";
    }
    if (!u::write_file(path, out)) { ui::error(this, "Could not write " + path); return; }
    status("Exported " + u::commas((long long)rows.size()) + " QSOs to " + path);
}
void App::backup_db() {
    Str path = ui::save_file(this, "Save a backup copy", "SQLite database|*.db", ".db",
                             "openlogbook_backup_" + u::utc_str("%Y%m%d_%H%M") + ".db");
    if (path.empty()) return;
    if (log->backup(path)) status("Backup written to " + path);
    else ui::error(this, "Backup failed: " + log->conn.err());
}

// ---------------------------------------------------------------- offline data
void App::update_data(StrVec which, const Str& fcc_zip) {
    if (busy_) { ui::info(this, "An update is already running."); return; }
    busy_ = true;
    auto* dlg = new ui::ProgressDialog(this, "Updating offline data");
    CallbookDB* cbp = cb.get();
    ui::run_bg<StrVec>(
        [dlg, which, fcc_zip, cbp]() {
            StatusFn st = [dlg](const Str& m) { ui::post([dlg, m]() { dlg->set_status(m); }); };
            ProgressFn pr = [dlg](int64_t d, int64_t t) { ui::post([dlg, d, t]() { dlg->set_progress(d, t); }); };
            StrVec results;
            for (auto& w : which) {
                if (dlg->cancel) break;
                try {
                    if (w == "cty") results.push_back("Country prefixes: " + std::to_string(update_cty(*cbp, st, pr, &dlg->cancel)) + " entities");
                    else if (w == "ised") results.push_back("Canada (ISED): " + u::commas(update_ised(*cbp, st, pr, &dlg->cancel)) + " callsigns");
                    else if (w == "pota_parks") results.push_back("POTA parks: " + u::commas(update_pota_parks(*cbp, st, pr, &dlg->cancel)) + " parks");
                    else if (w == "fcc") results.push_back("USA (FCC): " + u::commas(update_fcc(*cbp, st, pr, &dlg->cancel, fcc_zip)) + " licences");
                } catch (Cancelled&) {
                    results.push_back(w + ": cancelled");
                    break;
                } catch (std::exception& e) {
                    results.push_back(w + ": FAILED - " + e.what());
                }
            }
            return results;
        },
        [this, dlg](StrVec results) {
            busy_ = false;
            dlg->finish();
            resolver->reload();
            ui::info(this, results.empty() ? "Nothing done" : u::join(results, "\n"), "Offline data");
        },
        [this, dlg](const Str& e) { busy_ = false; dlg->finish(); ui::error(this, e); });
}
void App::import_fcc_file() {
    Str path = ui::open_file(this, "Select FCC l_amat.zip", "ZIP|*.zip");
    if (!path.empty()) update_data({"fcc"}, path);
}
void App::show_data_status() {
    auto meta = cb->get_meta();
    long long total = 0;
    try {
        auto c = cb->connect();
        total = u::to_int(c->scalar("SELECT COUNT(*) FROM callbook", {}, "0")).value_or(0);
    } catch (...) {}
    auto m = [&](const Str& k, const Str& d) { Str v = u::get(meta, k); return v.empty() ? d : v; };
    Str msg = "Country prefixes: " + m("cty_count", "0") + " entities, updated " + fmt_stamp(m("cty_updated", "never")) + "\n" +
              "USA (FCC): " + u::commas(u::to_int(m("fcc_count", "0")).value_or(0)) + " licences, updated " + fmt_stamp(m("fcc_updated", "never")) + "\n" +
              "Canada (ISED): " + u::commas(u::to_int(m("ised_count", "0")).value_or(0)) + " callsigns, updated " + fmt_stamp(m("ised_updated", "never")) + "\n" +
              "POTA parks: " + u::commas(u::to_int(m("pota_parks_count", "0")).value_or(0)) + " parks, updated " + fmt_stamp(m("pota_parks_updated", "never")) +
              "\n\nTotal offline callbook records: " + u::commas(total) + "\n\nData folder: " + u::data_dir() +
              (data_schedule(settings).every != "never"
                   ? "\n\nAll of them are updated " + schedule_text(data_schedule(settings)) + " (Data menu)."
                   : Str("\n\nThe automatic update is off. Use Data > Update ALL offline data every week or two."));
    ui::info(this, msg, "Offline data");
}

// ---------------------------------------------------------------- maps
void App::map_current() {
    Str call = u::upper(u::trim(get("call")));
    if (call.empty()) { ui::info(this, "Enter a callsign first."); return; }
    if (several_calls()) { ui::info(this, "The map shows one station at a time. Log the contacts, then highlight them and choose Map selected."); return; }
    Row res = lookup_result_ ? *lookup_result_ : Row{{"call", call}};
    double la, lo;
    Str q;
    bool have = current_location(la, lo, q);
    if (have) { res["lat"] = u::fmt("%.6f", la); res["lon"] = u::fmt("%.6f", lo); res["loc_quality"] = q; }
    for (auto k : {"name", "qth", "state", "country", "gridsquare"}) if (!get(k).empty()) res[k] = get(k);
    res.erase("my_gridsquare");   // not logged yet: the path starts where I am now
    if (!have && u::get(res, "lat").empty()) {
        ui::info(this, "No location known for this station.\nRun a lookup, enter a grid square, or update offline data.");
        return;
    }
    show_contact_map(res, have && q != "grid");
}
MapWindow* App::get_map() {
    if (!map_win) map_win = new MapWindow(this);
    map_win->home = grid_to_latlon(my_grid());
    map_win->home_call = u::get(settings, "station_callsign");
    map_win->units = u::get(settings, "units", "mi");
    return map_win;
}
void App::show_contact_map(Row info, bool approx) {
    double lat, lon;
    auto a = u::to_double(u::get(info, "lat")), b = u::to_double(u::get(info, "lon"));
    if (a && b) { lat = *a; lon = *b; }
    else if (auto ll = grid_to_latlon(u::get(info, "gridsquare"))) { lat = ll->lat; lon = ll->lon; }
    else if (auto e = resolver->resolve(u::get(info, "call"))) { lat = e->lat; lon = e->lon; approx = true; }
    else { ui::info(this, "No location known for this station."); return; }
    MapPoint p;
    p.call = u::get(info, "call"); p.lat = lat; p.lon = lon; p.approx = approx;
    p.name = u::get(info, "name"); p.qth = u::get(info, "qth"); p.state = u::get(info, "state");
    p.country = u::get(info, "country"); p.band = u::get(info, "band");
    if (!u::get(info, "qso_date").empty())
        p.lines = {fmt_date(info["qso_date"]) + " " + u::get(info, "band") + " " + adif_to_display_mode(u::get(info, "mode"), u::get(info, "submode"))};
    if (info.count("my_gridsquare")) p.my_grids = {valid_grid(info["my_gridsquare"])};
    MapWindow* mw = get_map();
    mw->set_data({p}, mw->home, mw->home_call, 0, mw->units, p.call, true);
}
void App::map_log(const Str& which, bool paths) {
    auto qsos = qsos_for(which);
    if (which == "selected" && qsos.empty()) { ui::info(this, "Select QSOs in the log first."); return; }
    if (which == "selected" && qsos.size() == 1) {
        Row q = qsos[0];
        double la, lo;
        bool approx;
        if (qso_location(q, resolver.get(), la, lo, approx)) {
            q["lat"] = u::fmt("%.6f", la);
            q["lon"] = u::fmt("%.6f", lo);
            show_contact_map(q, approx);
        } else ui::info(this, "No location known for this QSO.");
        return;
    }
    Str title = which == "selected" ? "Selected QSOs" : which == "shown" ? "Log view" : which == "all" ? "Entire log" : "Log";
    get_map()->plot_qsos(qsos, title, paths ? std::optional<bool>(true) : std::nullopt);
}

// ---------------------------------------------------------------- settings
void App::check_net_menu(const Str& m) {
    CheckMenuRadioItem(menu_, M_NET_OFF, M_NET_CLIENT, m == "server" ? M_NET_SERVER : m == "client" ? M_NET_CLIENT : M_NET_OFF,
                       MF_BYCOMMAND);
}
void App::open_settings(int tab) { open_settings_dialog(this, tab); }
void App::view_menu_checks() {   // View > Contacts in log list and Color scheme: tick the one in use
    static const char* lims[] = {"All", "1000", "5000", "10000"};
    Str lim = u::get(settings, "log_limit", "All");
    for (int i = 0; i < 4; i++) CheckMenuItem(menu_, M_LIMIT + i, MF_BYCOMMAND | (lim == lims[i] ? MF_CHECKED : MF_UNCHECKED));
    for (int k = 0; k < 3; k++) {
        CheckMenuItem(menu_, M_DATE_PAT + k, MF_BYCOMMAND | (u::shown.date == DATE_PATTERNS[k][0][0] ? MF_CHECKED : MF_UNCHECKED));
        if (k < 2) CheckMenuItem(menu_, M_FREQ_UNIT + k, MF_BYCOMMAND | (u::shown.khz == (k == 1) ? MF_CHECKED : MF_UNCHECKED));
    }
    for (int k = 0; k < 6; k++) {   // in kHz the third place is one hertz: no more are kept
        const int places = u::shown.khz ? std::min(u::shown.dec, 3) : u::shown.dec;
        CheckMenuItem(menu_, M_FREQ_DEC + k, MF_BYCOMMAND | (places == k + 1 ? MF_CHECKED : MF_UNCHECKED));
        EnableMenuItem(menu_, M_FREQ_DEC + k, MF_BYCOMMAND | (u::shown.khz && k > 2 ? MF_GRAYED : MF_ENABLED));
    }
    Str sc = u::get(settings, "color_scheme", "Standard");
    int i = 0;
    for (auto& c : ui::color_schemes()) CheckMenuItem(menu_, M_SCHEME + i++, MF_BYCOMMAND | (c.first == sc ? MF_CHECKED : MF_UNCHECKED));
    CheckMenuItem(menu_, M_DARK, MF_BYCOMMAND | (u::get(settings, "color_dark") == "1" ? MF_CHECKED : MF_UNCHECKED));
}
void App::apply_theme(const Str& name) {
    ui::set_theme(name, u::get(settings, "color_dark") == "1");
    contest_event("theme", "name", name);
}
void App::apply_settings(const Settings& s) {
    for (auto& [k, v] : s) settings[k] = v;
    log->set_settings(s);
    if (s.count("op_initials")) initials_changed();
    else contest_event("settings");
    clusters_apply(settings);
    set_download_urls(settings);
    configure_qrz();
    wsjtx_apply();
    if (prev_.hwnd) InvalidateRect(prev_.hwnd, nullptr, FALSE);   // Dups settings
    ui::set_check(qrz_live_, u::get(settings, "qrz_upload_live") == "1");
    apply_theme(u::get(settings, "color_scheme", "Standard"));
    start_rig();
    refresh_log();
    if (lookup_result_) {
        add_path(*lookup_result_, u::get(settings, "my_gridsquare"));
        render_info();
    }
}

// ---------------------------------------------------------------- rig control
static const int RIG_RETRIES = 3;
static const int RIG_RETRY_DELAY_MS = 5000;

void App::color_rig_label(COLORREF bg, COLORREF fg) { color(rig_lbl_, fg, bg); }

void App::stop_rig() {
    keyer_receive();
    rig_panel_receive();
    rig_gen_++;
    if (rig_stop_) {
        rig_stop_->store(true);
        if (rig_cv_) rig_cv_->notify_all();
    }
    if (rig_done_) {
        // let the poll thread finish its current read and release the port (like the Python join(timeout=4))
        double start = u::mono_seconds();
        while (!rig_done_->load() && u::mono_seconds() - start < 4.0) Sleep(20);
        rig_done_.reset();
    }
    {
        std::lock_guard<std::mutex> g(rig_mx_);
        rig_.reset();
    }
    ui::set_text(rig_lbl_, "Rig: off");
    rig_state_ = "ok";
    uncolor(rig_lbl_);
    ui::set_text(lamp_, " RIG OFF ");
    color(lamp_, RGB(255, 255, 255), RGB(0x9e, 0x9e, 0x9e));
}

void App::start_rig() {
    if (rig_left_alone()) { close_keyer(); close_rig_panel(); }   // WSJT-X has the radio
    ui::enable(rig_btn_, !rig_left_alone());
    ui::enable(voice_btn_, !rig_left_alone());
    stop_rig();
    rig_panel_changed(this);
    Str kind = u::get(settings, "rig_type", "none");
    if (kind == "none" || kind.empty()) return;
    if (rig_left_alone()) {   // the other program controls the radio: don't open its port, and don't report it as lost
        clear_meters();
        ui::set_text(lamp_, "External");
        color(lamp_, RGB(255, 255, 255), RGB(0x45, 0x5a, 0x64));
        ui::set_text(rig_lbl_, "Rig: left to the external program");
        return;
    }
    int gen = ++rig_gen_;
    auto stop = std::make_shared<std::atomic<bool>>(false);
    auto cv = std::make_shared<std::condition_variable>();
    auto mx = std::make_shared<std::mutex>();
    auto done = std::make_shared<std::atomic<bool>>(false);
    rig_stop_ = stop;
    rig_cv_ = cv;
    rig_done_ = done;
    rig_state_ = "ok";
    uncolor(rig_lbl_);
    Settings s = settings;
    Str label = kind == "cat" ? u::get(s, "cat_model", "CAT") : kind;
    double poll = 1.0;
    if (auto ms = u::to_int(u::get(s, "cat_poll_ms", "1000"))) poll = std::min(5.0, std::max(0.5, *ms / 1000.0));
    auto wait = [stop, cv, mx](double secs) {
        std::unique_lock<std::mutex> lk(*mx);
        cv->wait_for(lk, std::chrono::milliseconds((int)(secs * 1000)), [&] { return stop->load(); });
    };
    std::thread([this, gen, stop, done, wait, s, kind, label, poll]() {
        struct Done { std::shared_ptr<std::atomic<bool>> d; ~Done() { d->store(true); } } done_guard{done};
        std::shared_ptr<Rig> rig;
        std::optional<std::pair<double, Str>> last;
        int fails = 0;
        auto post = [this, gen](std::function<void()> fn) {
            ui::post([this, gen, fn]() { if (gen == rig_gen_) fn(); });
        };
        while (!stop->load()) {
            try {
                if (!rig) {
                    if (kind == "cat") rig = std::shared_ptr<Rig>(make_cat_rig(s).release());
                    else rig = std::shared_ptr<Rig>(make_net_rig(kind, u::get(s, "rig_host"), u::get(s, "rig_port")).release());
                    post([this, rig]() { std::lock_guard<std::mutex> g(rig_mx_); rig_ = rig; });
                }
                while (!stop->load() && u::mono_seconds() < rig->quiet) wait(0.05);
                RigReading r = rig->read();
                if (stop->load()) break;
                if (fails) {
                    fails = 0;
                    post([this]() { rig_state("ok", 0, ""); });
                }
                auto cur = std::make_pair(std::round(r.mhz * 1e6) / 1e6, r.mode);
                if (!last || *last != cur) {
                    last = cur;
                    post([this, r]() { rig_update(r.mhz, r.mode); });
                }
                Str txt = "Rig (" + label + "): " + freq_text(r.mhz) + " " + freq_unit() + " " + r.mode +
                          (r.power ? "  set " + std::to_string(*r.power) + " W" : "");
                post([this, r, txt]() {
                    rig_meters(&r.meters, r.power);
                    ui::set_text(rig_lbl_, txt);
                });
            } catch (std::exception& e) {
                last.reset();
                if (rig) { try { rig->close(); } catch (...) {} }
                rig.reset();
                post([this]() { std::lock_guard<std::mutex> g(rig_mx_); rig_.reset(); });
                if (stop->load()) break;
                fails++;
                Str msg = label + ": " + Str(e.what()).substr(0, 70);
                if (fails > RIG_RETRIES) {
                    int n = fails - 1;
                    post([this, n, msg]() { rig_state("lost", n, msg); });
                    return;
                }
                int n = fails;
                post([this, n, msg]() { rig_state("retry", n, msg); });
                wait(RIG_RETRY_DELAY_MS / 1000.0);
                continue;
            }
            wait(poll);
        }
        if (rig) { try { rig->close(); } catch (...) {} }
    }).detach();
}

void App::show_s_level(int raw) {
    raw = std::clamp(raw, 0, 241);
    if (raw == s_level_) return;
    s_level_ = raw;
    s_bar_->redraw();
}
void App::clear_meters() {
    rig_meters(nullptr, std::nullopt);
    last_pw_set_.clear();
    ui::set_text(rp_set_, "Set: --");
    ui::set_text(rp_swr_, "SWR --");
    uncolor(rp_swr_);
    ui::set_text(rp_s_, "--");
    show_s_level(0);
}
void App::rig_state(const Str& state, int n, const Str& msg) {
    rig_state_ = state;
    if (state == "ok") { uncolor(rig_lbl_); return; }
    clear_meters();
    if (state == "retry") {
        ui::set_text(lamp_, u::fmt("RETRY %d/%d", n, RIG_RETRIES));
        color(lamp_, RGB(0x5d, 0, 0), RGB(0xef, 0x9a, 0x9a));
        color_rig_label(RGB(0xff, 0xcd, 0xd2), RGB(0x5d, 0, 0));
        ui::set_text(rig_lbl_, u::fmt("Rig connection lost - reconnecting (%d/%d) - ", n, RIG_RETRIES) + msg);
    } else {
        ui::set_text(lamp_, "RIG LOST");
        color(lamp_, RGB(255, 255, 255), RGB(255, 0, 0));
        color_rig_label(RGB(255, 0, 0), RGB(255, 255, 255));
        ui::set_text(rig_lbl_, "Rig LOST after " + std::to_string(n) +
                                   " reconnect attempts - click the red lamp to reconnect  (" + msg + ")");
        status("Rig connection lost - polling stopped");
    }
}
void App::reconnect_rig() {
    if (u::get(settings, "rig_type", "none") == "none") {
        status("No rig interface set (Settings > Rig control)");
        return;
    }
    if (rig_left_alone()) {
        status("An external program has the radio. To connect it here, turn off Tools > External Logging.");
        return;
    }
    status("Reconnecting to rig...");
    ui::set_text(lamp_, "CONNECT");
    color(lamp_, RGB(255, 255, 255), RGB(0x9e, 0x9e, 0x9e));
    uncolor(rig_lbl_);
    start_rig();
}
void App::tune_rig(bool set_mode) {
    std::shared_ptr<Rig> rig;
    { std::lock_guard<std::mutex> g(rig_mx_); rig = rig_; }
    if (!rig) {
        if (rig_state_ == "lost") {
            reconnect_rig();
            status("Rig was lost - reconnecting; press Tune rig again once it is connected");
        } else status(rig_left_alone() ? "An external program has the radio. To connect it here, turn off Tools > External Logging."
                                       : "Rig not connected (Settings > Rig control)");
        return;
    }
    auto mhz = u::to_double(get("freq"));
    if (!mhz) { status("Enter a frequency first"); return; }
    Str mode = get("mode");
    double f = *mhz;
    ui::run_bg<double>(
        [rig, f, mode, set_mode]() {
            rig->set_freq(f);
            if (set_mode && !mode.empty()) rig->set_mode(mode, f);
            return f;
        },
        [this, mode, set_mode](double r) {
            if (rig_hold_ > 0) rig_hold_ = u::mono_seconds() + 1.5;
            status("Rig tuned to " + freq_text(r) + " " + freq_unit() + " " + (set_mode ? mode : ""));
        },
        [this](const Str& e) {
            rig_hold_ = 0;
            if (rig_last_) rig_update(rig_last_->first, rig_last_->second);   // show where the rig really is
            status("Could not tune rig: " + e);
        });
}
// A station clicked in the DX spotter: fill a fresh form, look the callsign up and tune the rig if there is one.
void App::use_spot(const Spot& s) {
    if (!pending_save_.empty() && u::upper(u::trim(get("call"))) == pending_save_) { status("Saving " + pending_save_ + " first - click the spot again"); return; }
    if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd);
    clear_form();
    for (auto k : {"pota_ref", "sota_ref", "wwff_ref", "gridsquare"}) { set(k, ""); autofill_.erase(k); }
    their_park_.clear();
    park_grid_.clear();
    {   // several stations at one park or summit on one frequency: all of them, so each is logged
        StrVec calls{s.call};
        for (auto& c : spot_together(s)) calls.push_back(c);
        set("call", u::join(calls, ", "));
    }
    if (s.mhz > 0) {
        double f = spot_dial_freq(s.mhz, s.mode);
        set("freq", spot_freq_text(f));
        set("band", freq_to_band(f));
    }
    if (!s.mode.empty()) {
        set("mode", s.mode);
        mode_changed();
    }
    // the clicked spot, and what the same station is spotted for besides: a park on a summit, a tile in a park
    auto on = spot_also(s);
    on.insert(on.begin(), {s.type, s.ref, s.grid});
    for (auto& r : s.refs) if (r.type == "WWFF") on.push_back(r);
    Str grid, grid_from;
    for (auto& r : on) {
        if (r.type == "POTA") set("pota_ref", r.refs);
        if (r.type == "SOTA") set("sota_ref", r.refs);
        if (r.type == "WWFF") set("wwff_ref", r.refs);
        if (r.type == "Tiles" && !r.refs.empty()) {
            Str c = u::trim(get("comment"));
            set("comment", (c.empty() ? c : c + "; ") + "Tiles on the Air " + r.refs);
        }
        // where the station is now, not its home: a tile or summit says it better than a whole park
        auto rank = [](const Str& t) { return t == "Tiles" ? 3 : t == "SOTA" ? 2 : 1; };
        if (!r.grid.empty() && (grid.empty() || rank(r.type) > rank(grid_from))) { grid = r.grid; grid_from = r.type; }
    }
    if (!grid.empty()) {
        set("gridsquare", grid);
        if (grid_from != "POTA") their_park_ = first_park("pota_ref");   // so the park's grid does not replace it
    }
    update_dupe();
    do_lookup(true);
    std::shared_ptr<Rig> rig;
    { std::lock_guard<std::mutex> g(rig_mx_); rig = rig_; }
    if (rig && s.mhz > 0) {
        rig_hold_ = u::mono_seconds() + 8;
        tune_rig(!s.mode.empty());
    }
}
void App::tune_to(double mhz, const Str& mode) {
    if (mhz <= 0) return;
    set("freq", spot_freq_text(mhz));
    set("band", freq_to_band(mhz));
    if (!mode.empty()) { set("mode", mode); mode_changed(); }
    update_dupe();
    std::shared_ptr<Rig> rig;
    { std::lock_guard<std::mutex> g(rig_mx_); rig = rig_; }
    if (rig) {
        rig_hold_ = u::mono_seconds() + 4;
        tune_rig(!mode.empty());
    } else status("Freq set to " + freq_text(mhz) + " " + freq_unit() + " (no rig connected)");
}
void App::rig_update(double mhz, const Str& mode0) {
    const Str mode = voice_key_mode(mode0);
    rig_last_ = std::make_pair(mhz, mode);
    if (u::mono_seconds() < rig_hold_) return;   // still changing to a spot
    if (GetFocus() == fld["freq"]) return;   // user is typing a frequency
    set("freq", mhz_text(mhz));
    Str disp = rig_mode_to_display(mode);
    Str cur = u::upper(get("mode"));
    static const StrVec plain = {"SSB", "CW", "AM", "FM", ""};
    if (!disp.empty() && !(disp == "FT8" && !in(plain, cur)) && disp != cur) {
        if (!(disp == "SSB" && (cur == "USB" || cur == "LSB"))) {
            set("mode", disp);
            mode_changed();
        }
    }
}
void App::rig_meters(const Meters* m, std::optional<int> power) {
    if (!m) {
        rig_tx = false;
        if (rig_state_ != "retry" && rig_state_ != "lost") {
            ui::set_text(lamp_, " NO RIG ");
            color(lamp_, RGB(255, 255, 255), RGB(0x9e, 0x9e, 0x9e));
        }
        return;
    }
    bool tx = m->has_tx && m->tx;
    rig_tx = tx;
    ui::set_text(lamp_, tx ? "  TX  " : m->has_tx ? "  RX  " : " ONLINE ");
    color(lamp_, RGB(255, 255, 255), tx ? RGB(0xd5, 0, 0) : RGB(0x2e, 0x7d, 0x32));
    if (power) ui::set_text(rp_set_, "Set: " + std::to_string(*power) + " W");
    if (tx) {
        if (m->po_w) {
            double po = *m->po_w;
            if (po > peak_po_) peak_po_ = po;
        }
        if (m->swr) {
            double swr = *m->swr;
            ui::set_text(rp_swr_, swr < 5.9 ? u::fmt("SWR %.1f", swr) : Str("SWR >5"));
            color(rp_swr_, RGB(0, 0, 0), swr >= 3 ? RGB(0xff, 0xcd, 0xd2) : swr >= 2 ? RGB(0xff, 0xf3, 0xc4) : RGB(0xdc, 0xed, 0xc8));
        }
    } else {
        uncolor(rp_swr_);
        if (m->s_raw) {
            show_s_level(*m->s_raw);
            ui::set_text(rp_s_, m->s_text);
        }
    }
    if (peak_po_ > 0) ui::set_text(rp_peak_, "Peak this QSO: " + fmt_w(peak_po_) + " W");
    Str val;
    if (u::get(settings, "cat_pwr_source", "set") == "measured" && peak_po_ > 0) val = fmt_w(peak_po_);
    else if (power) val = std::to_string(*power);
    else return;
    if (val != last_pw_set_) {
        last_pw_set_ = val;
        set("tx_pwr", val);
    }
}

// ---------------------------------------------------------------- backup / exit
// "Backup In Progress! / Please Stand By!" in 24 pt letters over the main window while the open or close backup runs.
// The backup runs on this thread, so the box is drawn once before it starts and taken down when it ends.
// A box of two big lines over the main window, e.g. "Backup In Progress!" / "Please Stand By!"
static HWND text_banner(HWND owner, const wchar_t* line1, const wchar_t* line2) {
    static HFONT big = CreateFontW(-ui::S(32), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    std::wstring both = std::wstring(line1) + L"\r\n" + line2;
    const wchar_t* text = both.c_str();
    HDC dc = GetDC(nullptr);
    HGDIOBJ old = SelectObject(dc, big);
    RECT tr{0, 0, 0, 0};
    DrawTextW(dc, text, -1, &tr, DT_CALCRECT | DT_CENTER);
    SelectObject(dc, old);
    ReleaseDC(nullptr, dc);
    int w = tr.right + ui::S(80), h = tr.bottom + ui::S(40);
    RECT o;
    GetWindowRect(owner, &o);
    if (IsIconic(owner) || !IsWindowVisible(owner)) {
        RECT wa = ui::usable_area(owner);
        o = wa;
    }
    HWND b = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_DLGMODALFRAME, L"STATIC", L"", WS_POPUP | WS_BORDER,
                             o.left + ((o.right - o.left) - w) / 2, o.top + ((o.bottom - o.top) - h) / 2, w, h, owner, nullptr,
                             GetModuleHandleW(nullptr), nullptr);
    if (!b) return nullptr;
    RECT cr;
    GetClientRect(b, &cr);
    const wchar_t* lines[] = {line1, line2};   // one box per line, together filling the window
    for (int i = 0; i < 2; i++) {
        int y0 = cr.bottom * i / 2, y1 = cr.bottom * (i + 1) / 2;
        HWND t = CreateWindowExW(0, L"STATIC", lines[i], WS_CHILD | WS_VISIBLE | SS_CENTER | SS_CENTERIMAGE, 0, y0,
                                 cr.right, y1 - y0, b, nullptr, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(t, WM_SETFONT, (WPARAM)big, FALSE);
    }
    ShowWindow(b, SW_SHOWNOACTIVATE);
    UpdateWindow(b);
    RedrawWindow(b, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    return b;
}
static HWND backup_banner(HWND owner) {
    HWND b = text_banner(owner, L"Backup In Progress!", L"Please Stand By!");
    if (const char* hold = getenv("HAMLOG_BANNER_HOLD")) Sleep(atoi(hold));   // test: keep it up long enough to look at
    return b;
}
void App::data_menu_checks() {
    DataSchedule d = data_schedule(settings);
    const bool days = d.every == "weekly" || d.every == "2weeks";
    for (int i = 0; i < 5; i++) CheckMenuItem(menu_, M_DATA_EVERY + i, MF_BYCOMMAND | (d.every == DATA_EVERY[i][0] ? MF_CHECKED : MF_UNCHECKED));
    for (int i = 0; i < 7; i++) {
        CheckMenuItem(menu_, M_DATA_DAY + i, MF_BYCOMMAND | (days && d.day == i ? MF_CHECKED : MF_UNCHECKED));
        EnableMenuItem(menu_, M_DATA_DAY + i, MF_BYCOMMAND | (days ? MF_ENABLED : MF_GRAYED));
    }
}
void App::set_data_schedule(const DataSchedule& d) {
    settings["data_every"] = d.every;
    settings["data_day"] = std::to_string(d.day);
    settings["fcc_weekly"] = d.every == "never" ? "0" : "1";   // for a version before 1.64
    log->set_settings({{"data_every", settings["data_every"]}, {"data_day", settings["data_day"]}, {"fcc_weekly", settings["fcc_weekly"]}});
    data_menu_checks();
    status(d.every == "never" ? Str("The offline data is no longer updated automatically.") : "The offline data is updated " + schedule_text(d) + ".");
    data_check();
}
void App::data_check() {
    if (busy_ || u::mono_seconds() < data_retry_at_) return;
    SYSTEMTIME lt;
    GetLocalTime(&lt);
    const Str since = data_due_before(data_schedule(settings), lt.wYear, lt.wMonth, lt.wDay);
    if (since.empty()) return;
    StrVec due;
    try {
        Settings meta = cb->get_meta();
        for (Str k : {"cty", "ised", "pota_parks", "fcc"})   // the big one last
            if (u::get(meta, k + "_updated") < since) due.push_back(k);
    } catch (std::exception&) { return; }
    if (due.empty()) return;
    busy_ = true;
    status("Automatic update: downloading the offline lists in the background...");
    struct Result { StrVec names, done, failed; bool cty = false; };
    CallbookDB* cbp = cb.get();
    ui::run_bg<Result>(
        [this, cbp, due]() {
            StatusFn st = [this](const Str& m) { ui::post([this, m]() { status("Automatic update: " + m); }); };
            Result r;
            for (auto& k : due) {   // one that fails does not stop the others
                Str name = k == "cty" ? "Countries" : k == "ised" ? "Canada" : k == "fcc" ? "USA" : "POTA parks";
                try {
                    long long n = k == "cty" ? update_cty(*cbp, st) : k == "ised" ? update_ised(*cbp, st) : k == "fcc" ? update_fcc(*cbp, st)
                                                                                                       : update_pota_parks(*cbp, st);
                    r.names.push_back(name);
                    r.done.push_back(name + " " + u::commas(n));
                    if (k == "cty") r.cty = true;
                } catch (std::exception& e) { r.failed.push_back(name + " (" + e.what() + ")"); }
            }
            return r;
        },
        [this](Result r) {
            busy_ = false;
            if (r.cty) resolver->reload();
            Str msg = r.done.empty() ? "" : "Databases updated: " + u::join(r.done, ", ") + ". ";
            if (!r.failed.empty()) {
                data_retry_at_ = u::mono_seconds() + 6 * 3600;   // only the failed ones are still due then
                msg = "Update failed: " + u::join(r.failed, ", ") + ". Tried again in 6 hours. " + msg;   // first: the line is short
            }
            status(msg);
            if (r.done.empty()) return;
            HWND b = text_banner(hwnd, L"Databases Updated!", u::W(u::join(r.names, ", ")).c_str());
            if (b) after(5000, [b]() { if (IsWindow(b)) DestroyWindow(b); });
        },
        [this](const Str& e) {
            busy_ = false;
            data_retry_at_ = u::mono_seconds() + 6 * 3600;
            status("Automatic update failed (tried again later): " + e);
        });
}
bool App::auto_backup(const Str& reason, bool notify) {
    flush_net_logs();
    if (log->remote()) {   // the net logs are on this computer all the same
        const Str dir = backup_folder(), call = u::replace_all(u::get(settings, "station_callsign", "log"), "/", "-");
        Str nets;
        if (!u::get(settings, "backup_dir").empty()) try {
            u::make_dirs(dir);
            nets = backup_net_logs(u::path_join(dir, "openlogbook_" + call + "_" + u::utc_str("%Y%m%d_%H%M%S") + "_" + reason));
            prune_net_logs(dir, (int)u::to_int(u::get(settings, "backup_keep", "20")).value_or(20));
        } catch (std::exception& e) {
            status(Str("Backup of the net logs FAILED: ") + e.what());
            if (notify) ui::error(this, Str("The net logs could not be backed up:\n") + e.what());
            return false;
        }
        if (notify) ui::info(this, "Backups of the shared log are made on the server computer." + (nets.empty() ? Str() : "\n\nThe net logs of this computer are saved as " + u::basename(nets)));
        return true;
    }
    auto& s = settings;
    if (u::get(s, "backup_dir").empty()) {
        if (notify) {
            ui::info(this, "Choose a backup folder first.");
            open_settings(3);
        }
        return true;
    }
    StrVec files;
    HWND banner = reason == "startup" || reason == "shutdown" ? backup_banner(hwnd) : nullptr;
    struct Down { HWND h; ~Down() { if (h) DestroyWindow(h); } } down{banner};
    try {
        files = make_backup(*log, backup_folder(), reason, (int)u::to_int(u::get(s, "backup_keep", "20")).value_or(20),
                            u::get(s, "backup_adif", "1") == "1", u::get(s, "station_callsign"));
    } catch (std::exception& e) {
        status(Str("Backup FAILED: ") + e.what());
        if (notify) ui::error(this, Str("Backup failed:\n") + e.what());
        return false;
    }
    s["last_backup"] = u::utc_str("%Y-%m-%d %H:%M UTC") + " (" + reason + ")";
    log->set_settings({{"last_backup", s["last_backup"]}});
    status("Backup (" + reason + ") written to " + (files.empty() ? s["backup_dir"] : u::dirname(files[0])));
    if (notify) {
        StrVec names;
        for (auto& f : files) names.push_back(u::basename(f));
        ui::info(this, "Backup written:\n" + u::join(names, "\n"));
    }
    return true;
}
void App::restore_backup() {
    Str start = u::get(settings, "backup_dir");
    if (start.empty()) start = u::data_dir();
    Str path = ui::open_file(this, "Restore log from backup", "OpenLogBook backup|*.db|All files|*.*", start);
    if (path.empty()) return;
    if (!ui::ask(this, "Replace the current log with this backup?\n\n" + u::basename(path) +
                           "\n\nYour current log is saved first in the data folder (log_before_restore_...db), "
                           "so this can be undone."))
        return;
    Str safety;
    try { safety = ::restore_backup(*log, path); } catch (std::exception& e) {
        ui::error(this, Str("Restore failed: ") + e.what());
        return;
    }
    settings = log->get_settings();
    refresh_log();
    ui::info(this, "Log restored (" + u::commas(log->count()) + " QSOs).\nPrevious log saved as " + u::basename(safety));
}
// The log this program keeps in its data folder; File > Open can show another one until the program is closed.
Str App::usual_log() { return u::path_join(u::data_dir(), "log.db"); }
bool App::other_log() {
    if (log->remote()) return false;
    std::error_code e;
    return !std::filesystem::equivalent(std::filesystem::u8path(log->path), std::filesystem::u8path(usual_log()), e) || e;
}
// Another log's backups go to a folder of their own, so they do not push out those of the usual log.
Str App::backup_folder() {
    Str d = u::get(settings, "backup_dir");
    if (d.empty()) d = u::path_join(u::data_dir(), "backups");
    if (!other_log()) return d;
    const Str n = u::basename(log->path);
    return u::path_join(d, n.substr(0, n.rfind('.')));
}
void App::open_log(Str path) {
    const Str net = u::get(settings, "net_mode");
    if (net == "client" || net == "server") {
        ui::info(this, net == "client" ? "This computer uses the log on another computer. To open a log here, choose Network > Off first."
                                       : "This computer shares its log with other computers. To open another log, choose Network > Off first.");
        return;
    }
    if (path.empty()) path = ui::open_file(this, "Open another log", "OpenLogBook log|*.db|All files|*.*", u::dirname(log->path));
    if (path.empty()) return;
    std::error_code ec;
    if (std::filesystem::equivalent(std::filesystem::u8path(path), std::filesystem::u8path(log->path), ec) && !ec) { ui::info(this, "This log is open now."); return; }
    try {
        if (!u::file_exists(path)) throw DbError("The file is not there.");
        Db d(path);
        try { d.scalar("SELECT COUNT(call || qso_date || time_on || band || mode) FROM qso"); }
        catch (std::exception&) { throw DbError("It is not an OpenLogBook log. A log in ADIF format comes in with File > Import ADIF file."); }
        try { if (sqlite3_db_readonly(d.handle(), "main")) throw DbError(""); d.exec("BEGIN IMMEDIATE"); d.exec("ROLLBACK"); }
        catch (std::exception&) { throw DbError("It cannot be changed: it is read-only, or another program is using it."); }
    } catch (std::exception& e) {
        ui::error(this, u::basename(path) + " cannot be opened.\n\n" + e.what());
        return;
    }
    if (!u::trim(get("call")).empty() && !ui::ask(this, "The contact with " + u::upper(u::trim(get("call"))) + " is not logged yet. Open the other log without it?")) return;
    open_next_ = path;
    restart_app();   // everything starts afresh with the other log
    open_next_.clear();
}
void App::on_exit() {
    flush_net_logs();
    while (!waiting_.empty()) log_several(waiting_[0].token, {});   // still being looked up: log them now
    if (u::get(settings, "backup_shutdown") == "1" && !u::get(settings, "backup_dir").empty()) {
        status("Backing up before exit...");
        UpdateWindow(hwnd);
        if (!auto_backup("shutdown")) {
            if (!ui::ask(this, "The shutdown backup failed:\n" + ui::text(status_) + "\n\nExit anyway?")) return;
        }
    }
    close_keyer();
    close_cw_decoder();
    close_rig_panel();
    if (rig_stop_) { rig_stop_->store(true); if (rig_cv_) rig_cv_->notify_all(); }
    rig_gen_++;
    if (map_win && map_win->hwnd) DestroyWindow(map_win->hwnd);
    if (spot_map && spot_map->hwnd) DestroyWindow(spot_map->hwnd);
    if (spot_win) { spot_win->close_view(); spot_win = nullptr; }   // the choice stays for the next start
    if (spot_dock) { delete spot_dock; spot_dock = nullptr; }
    close_net_logs();
    bool again = restart_;
    DestroyWindow(hwnd);
    if (again) spawn_again();
}
// Spread the Previous QSOs columns over the list's width (keeping their proportions).
void App::fit_prev_columns() {
    if (!prev_.hwnd) return;
    static const int base[] = {82, 48, 50, 60, 45};
    RECT r;
    GetClientRect(prev_.hwnd, &r);
    int avail = r.right - GetSystemMetrics(SM_CXVSCROLL) - ui::S(2), total = 0;
    for (int b : base) total += ui::S(b);
    if (avail <= total) {
        for (int i = 0; i < 5; i++) ListView_SetColumnWidth(prev_.hwnd, i, ui::S(base[i]));
        return;
    }
    int used = 0;
    for (int i = 0; i < 5; i++) {
        int w = i < 4 ? ui::S(base[i]) * avail / total : avail - used;
        ListView_SetColumnWidth(prev_.hwnd, i, w);
        used += w;
    }
}
// Log list: each column just wide enough for its contents, Comment / Notes takes whatever is left.
// A column the user has dragged to another width keeps that width.
void App::fit_log_columns(bool measure) {
    HWND lv = logv_.hwnd;
    if (!lv) return;
    const int n = (int)log_keys_.size(), last = n - 1;
    if (n == 0) return;
    if (log_w_.empty()) { log_w_.assign(n, 0); log_set_.assign(n, 0); log_user_.assign(n, false); measure = true; }
    for (int c = 0; c < last; c++)
        if (log_set_[c] && ListView_GetColumnWidth(lv, c) != log_set_[c]) {
            log_user_[c] = true;
            log_w_[c] = ListView_GetColumnWidth(lv, c);
        }
    if (measure) {
        // long free-text columns are capped so that one odd entry cannot crowd out the comments
        HDC dc = GetDC(lv);
        HFONT font = (HFONT)SendMessageW(lv, WM_GETFONT, 0, 0);
        HGDIOBJ of = SelectObject(dc, font);
        // text widths are remembered: the log is measured again after every save and search
        static std::unordered_map<Str, int> known;
        static HFONT known_font = nullptr;
        if (font != known_font || known.size() > 200000) { known.clear(); known_font = font; }
        auto width = [&](const Str& s) {
            auto it = known.find(s);
            if (it != known.end()) return it->second;
            std::wstring w = u::W(s);
            SIZE z{};
            GetTextExtentPoint32W(dc, w.c_str(), (int)w.size(), &z);
            return known[s] = (int)z.cx;
        };
        for (int c = 0; c < last; c++) {
            if (log_user_[c]) continue;
            wchar_t head[64] = L"";
            LVCOLUMNW lc{};
            lc.mask = LVCF_TEXT; lc.pszText = head; lc.cchTextMax = 64;
            ListView_GetColumn(lv, c, &lc);
            int w = width(u::N(head));
            for (int i = 0; i < logv_.count(); i++) {
                const Str& s = logv_.row(i)[c];
                if (!s.empty()) w = std::max(w, width(s));
            }
            w += ui::S(14);   // cell padding
            int cap = log_col(log_keys_[c])->cap;
            log_w_[c] = cap ? std::min(w, ui::S(cap)) : w;
        }
        SelectObject(dc, of);
        ReleaseDC(lv, dc);
    }
    RECT wr;
    GetWindowRect(lv, &wr);
    int avail = (wr.right - wr.left) - 2 * GetSystemMetrics(SM_CXEDGE) - GetSystemMetrics(SM_CXVSCROLL), used = 0;
    // narrow window: take the shortfall from the long text columns if that avoids a scroll bar
    std::vector<int> w = log_w_;
    std::map<int, int> least;
    for (int c = 0; c < last; c++) if (int l = log_col(log_keys_[c])->least) least[c] = l;
    int need = ui::S(140) - avail, slack = 0;
    for (int c = 0; c < last; c++) need += w[c];
    for (auto& [c, m] : least) if (!log_user_[c]) slack += std::max(0, w[c] - ui::S(m));
    if (need > 0 && slack >= need)   // only when that makes them all fit; otherwise the list scrolls sideways
        for (auto& [c, m] : least)
            if (!log_user_[c]) w[c] -= (int)std::ceil(std::min(1.0, (double)need / slack) * std::max(0, w[c] - ui::S(m)));
    SendMessageW(lv, WM_SETREDRAW, FALSE, 0);
    for (int c = 0; c < last; c++) {
        if (ListView_GetColumnWidth(lv, c) != w[c]) ListView_SetColumnWidth(lv, c, w[c]);
        log_set_[c] = ListView_GetColumnWidth(lv, c);
        used += log_set_[c];
    }
    ListView_SetColumnWidth(lv, last, std::max(ui::S(140), avail - used));
    SendMessageW(lv, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(lv, nullptr, TRUE);
}
LRESULT App::handle(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_INITMENUPOPUP && (HMENU)wp == contest_menu_) fill_contest_menu();
    if (msg == WM_SIZE) {
        LRESULT r = Window::handle(msg, wp, lp);
        fit_prev_columns();
        fit_log_columns(false);
        fit_clocks();
        return r;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    // Esc / Enter reach the dialog manager as IDCANCEL / IDOK: never let them close the main window
    if (msg == WM_COMMAND && !lp && (LOWORD(wp) == IDCANCEL || LOWORD(wp) == IDOK)) return 0;
    return Window::handle(msg, wp, lp);
}
