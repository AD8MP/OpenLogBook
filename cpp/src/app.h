// OpenLogBook main window.
#pragma once
#include "ui.h"
#include "database.h"
#include "datasources.h"
#include "qrz.h"
#include "cat.h"
#include "bands.h"
#include <condition_variable>

class MapWindow;
struct Spot;
struct SpotFound;
struct SpotView;

bool is_confirmed(const Row& q);
extern const StrVec US_STATES;
struct ContestDate { Str name, file; int64_t start = 0, end = 0; Str due; };   // start 0: no dates, and due says why
std::vector<ContestDate> contest_dates(int year);   // contests.cpp: what each module in the contest folder says, by name
Str contest_calendar_path();
void contest_calendar(class App* app, bool create);   // calendar.cpp: make the list and show it, or show the one made before
void no_qsl_yet(std::map<Str, Str>& q);               // a new contact: QSL card sent and received are N
std::vector<std::pair<Str, Str>> contest_guides();   // contests.cpp: the User's Guide topics of the contest modules, with the submenu each is in

class App : public ui::Window {
public:
    App();
    ~App();
    void start();

    // shared state
    std::unique_ptr<LogDB> log;
    std::unique_ptr<CallbookDB> cb;
    std::unique_ptr<CountryResolver> resolver;
    Settings settings;
    std::shared_ptr<QRZLookup> qrz;
    std::shared_ptr<HamQTHLookup> hamqth;
    std::shared_ptr<Lookup> lookup;
    std::vector<long long> shown_ids;
    MapWindow* map_win = nullptr;
    MapWindow* spot_map = nullptr;        // the DX spot map, while open
    SpotView* spot_win = nullptr;         // DX spotter in its own window, while open
    SpotView* spot_dock = nullptr;        // ... or in the right half of the New contact block
    void set_spot_view(const Str& view);  // "off", "dock" or "window"; remembered
    void spot_view_changed(const Str& view);
    Str my_grid();                        // grid for this contact: my POTA park's if one is entered, else Settings

    // actions used by dialogs
    void status(const Str& s);
    void stamp_time_on();
    void use_spot(const Spot& s);         // put a spotted station in New contact and tune the rig
    void tune_to(double mhz, const Str& mode = "");   // band plan click: the form's Freq / Band (and Mode), and the rig
    void fit_prev_columns();
    void fit_log_columns(bool measure);
    void apply_settings(const Settings& s);
    void apply_theme(const Str& name);
    bool auto_backup(const Str& reason, bool notify = false);
    void restore_backup();
    void refresh_log();
    void list_contacts(const std::vector<long long>& ids, const Str& what);   // show just these in the log list
    void upload_qrz(const Str& which, std::vector<long long> ids = {});
    void open_settings(int tab = 0);
    void stop_rig();
    std::shared_ptr<Rig> rig_now() { std::lock_guard<std::mutex> g(rig_mx_); return rig_; }
    HWND rig_btn_ = nullptr;             // Rig Control
    HWND voice_btn_ = nullptr;           // Voice Key
    HWND lookup_btn_ = nullptr, map_btn_ = nullptr;
    HWND more_btn_[4] = {};              // Rig Control, Voice Key, CW Keyer, CW Decode: can be hidden
    ui::Grid* buttons_ = nullptr;
    std::vector<ui::Item> button_items_;
    void show_buttons();
    // Serial numbers sent: ticked, each new contact gets the number in the box, and the box goes up by one
    HWND serial_chk_ = nullptr, serial_box_ = nullptr;
    int serial_state_ = 0;                // 0 not shown, 1 in the row of buttons, 2 below it (a narrow window)
    bool serial_auto();                   // shown and ticked: Serial Sent is filled in with the next number
    void serial_form();
    bool serial_shown();                  // while Serial Sent or Serial Rcvd is a column of the log list
    int serial_next();
    void serial_set(int n);
    bool serial_take(Row& q);             // gives q the next number, unless it has one or the box is not ticked
    void serial_columns();                // the columns changed: show or hide the tick and its number
    void voice_keys(bool on);            // Voice Key has F1 to F12: the usual ones need Shift
    std::shared_ptr<class PaintBox> s_bar_;   // the S meter
    int s_level_ = 0;                    // 0 (S0) to 120 (S9) to 241 (S9+60dB)
    void show_s_level(int raw);
    Str form(const Str& k) { return get(k); }   // what a box of New Contact holds
    std::atomic<bool> rig_tx{false};     // the radio said it transmits
    bool rig_left_alone() { return u::get(settings, "wsjtx_enabled") == "1"; }   // WSJT-X / JTDX has the radio
    void clear_meters();
    void start_rig();
    MapWindow* get_map();
    void show_contact_map(Row info, bool approx);
    void set_selection(long long id);
    std::pair<StrVec, std::set<Str>> tab_order();
    void apply_tab_order();
    std::set<Str> carry_fields();
    static bool may_carry(const Str& k);
    StrVec tab_fields();
    Str backup_folder();
    static Str usual_log();
    bool other_log();
    void open_log(Str path = "");
    StrVec default_tab_order;
    // View > New Contact layout (formlayout.cpp has the window)
    std::vector<struct FormLayout> form_layouts();
    void save_form_layouts(const std::vector<struct FormLayout>& v);
    Str form_layout_name();               // the one in use, "Default" for the built-in one
    void use_form_layout(const Str& name);
    bool form_docked() { return docked_; }
    int form_rows_fit(bool docked);       // rows of boxes there is room for on this screen
    bool form_shows(const Str& key) const { return !custom_ ? !extra_.count(key) : shown_.count(key) > 0; }
    StrVec form_extras_shown();
    static const std::map<Str, Str>& FIELD_TITLES();
    static const StrVec DEFAULT_CARRY;
    Row lookup_now(const Str& call, StrVec& errors);   // synchronous (call from worker threads)

    // Network menu (lan_ui.cpp)
    Str net_mode();                       // "off", "server" or "client"
    void set_net_mode(const Str& want);
    void open_network_window();
    void update_net_ui();
    void restart_app();
    // Edit > Undo (undo.cpp keeps the steps), Tools > Lookup methods (logtools.cpp)
    void undo();
    void undo_changed();                  // a step was added or undone: the menu says what Undo would undo
    void set_lookup_methods(const Str& v);
    void set_log_columns(const Str& v);   // View > Log columns: chosen keys, comma separated, in order
    StrVec log_columns();                 // the keys shown in the log list, in order
    Str weather_now();                       // "38°F / 3°C, RH 83%, clouds 100%, wind S 10 mph"; "" while it is not known
    std::vector<long long> selected_ids();   // highlighted in the log list
    std::vector<Str> add_net_contacts(ui::Window* over, std::vector<Row>& qsos, const StrVec& had);   // Net Logs: asks first; the net_id of each one logged
    // Contest menu: the modules in the contest folder (contests.cpp)
    enum { M_CONTEST = 500, M_CONTEST_WEB = 600, M_CONTEST_FOLDER };   // one menu item per module (500 + n)
    enum { M_CALENDAR_NEW = 610, M_CALENDAR_SHOW };
    void fill_contest_menu();
    void contest_menu_actions();
    void open_contest(const Str& file);
    void contest_event(const Str& what, const Str& key = "", const Str& value = "");   // tell the modules that are open
    void contest_changed(const Str& db);  // a contest log changed on another computer
    void initials_changed();              // Operator initials setting changed: refill the Op boxes
    HMENU contest_menu_ = nullptr;
    Str form_value(const Str& k) { return get(k); }

    bool pre_translate(MSG& m) override;
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override;
private:
    // form
    std::map<Str, HWND> fld;              // FORM_FIELDS + "notes"
    HWND realtime_, dupe_, clock_utc_, clock_loc_, weather_, wind_, act_lbl_, qrz_live_, info_, count_lbl_;
    HWND search_, filter_, status_, rig_lbl_, utc_lbl_, net_lbl_ = nullptr;
    int net_timer_ = 0;
    bool restart_ = false;
    Str open_next_;
    void start_server(bool quiet);
    void want_off();
    void log_changed_elsewhere();
    void net_state(bool online);
    void spawn_again();
    void check_net_menu(const Str& mode);
    HWND lamp_, rp_set_, rp_swr_, rp_s_, rp_peak_;
    ui::ListView prev_, logv_;
    std::vector<int> log_w_, log_set_;   // log column widths: wanted / last applied
    std::vector<bool> log_user_;         // dragged by the user
    Str only_ids_, only_name_;           // list_contacts: the ids as JSON, and its line in the filter box
    StrVec log_keys_;                    // the columns now in the log list
    struct PrevQso { long long t; Str band, mode; };   // Previous QSOs rows: UTC seconds, band, display mode
    std::vector<PrevQso> prev_info_;
    COLORREF prev_row_bg(int row);       // red for a recent dup (Settings > Station > Dups)
    void build_log_columns();
    void view_menu_checks();
    Str get(const Str& k);
    void set(const Str& k, const Str& v);
    Str key_of(HWND h);                  // form key for a control (or its combo parent)
    void build_menu();
    void build_ui();
    void build_radio_panel(ui::Grid* g);
    void log_height(int room);          // how high the log list is, in a window with this much room
    void form_again();                    // arrange it again as it is
    void layout_saved(const struct FormLayout& l, bool docked);
    void show_boxes();                    // hide what the layout leaves out, and drop what was typed there
    void make_extra(const Str& key);      // a box for a field that is not on the default form
    void extra_hints();
    void fill_layout_menu();
    bool custom_ = false;                 // a saved layout is in use, not the default
    std::set<Str> shown_, extra_;         // what the saved layout shows; the boxes that only saved layouts have
    StrVec form_order_, tab_all_;         // the saved layout's boxes in reading order; every box Tab knows, also the skipped
    HMENU layout_menu_ = nullptr;
    void layout_form(bool docked);       // arrange the form over the whole block, or its left half
    ui::Grid *block_ = nullptr, *form_ = nullptr, *dock_ = nullptr;
    std::map<Str, HWND> lbl_;            // label of each form box
    HWND park_box_ = nullptr;
    bool docked_ = false;
    bool small_ = false;                 // View > Small screen: a compact layout that fits a 1366 x 768 screen
    ui::Grid* info_grid_ = nullptr;
    void set_small(bool on);             // switch the layout (saved as main_small)

    // POTA parks -> grid squares
    Str first_park(const Str& key);      // "" unless a complete park number is entered
    const ParkInfo* park_known(const Str& ref);
    void with_park(const Str& ref, std::function<void(const ParkInfo&)> fn);
    void parks_changed();
    std::map<Str, std::pair<ParkInfo, double>> parks_;   // answers so far, and when
    std::map<Str, std::vector<std::function<void(const ParkInfo&)>>> park_wait_;
    Str their_park_, my_park_, park_grid_, save_wait_;
    std::vector<std::pair<Str, Str>> place_keys();   // program and lookup key of each of their parks / summits
    void update_place_note();                        // their names, in Comment
    void strip_place_note();
    Str place_note_;                                 // the text put there, e.g. "POTA: Acadia National Park"
    int park_timer_ = 0;
    bool suppress_ = false;

    // behaviour
    void tick();
    void call_changed();
    void freq_changed();
    Str freq_exact_;                     // MHz: what the Freq box shows, before rounding
    void read_shown();                   // settings -> u::shown
    void set_shown(const Str& key, const Str& value);   // View > Date pattern, View > Frequency
    void band_selected();
    void mode_changed();
    void grid_changed();
    void ref_upper(const Str& k);
    void update_activation();
    void clear_form();
    void show_weather(const Str& rows);
    void place_clocks(bool side);        // the weather under the clocks, or to their right
    void fit_clocks();
    ui::Grid* clock_grid_ = nullptr;     // the clocks and the weather
    int clocks_need_ = 0;                // how wide they are side by side
    bool wx_side_ = false;
    void update_weather();               // every 15 minutes, for the station grid square
    double wx_next_ = 0, wx_time_ = 0;   // monotonic seconds: next request / last good answer
    Str wx_key_;                         // grid and units the line was made for
    bool wx_busy_ = false;
    void carry_from_log();
    void call_enter();
    void finish_pending_save(const Str& call);
    void do_lookup(bool force = false);
    void apply_lookup(const Row& res);
    void clear_info();
    void show_quick(const Str& call, const std::optional<CountryHit>& ent);
    bool current_location(double& lat, double& lon, Str& quality);
    void render_info();
    void station_text(HWND t, const Row& res, const Str& call, bool one);   // one: the station in the form, else one of several
    void update_dupe();
    std::optional<Row> form_qso(Str& err, const Str& one = "");   // one: this callsign, not the Callsign box
    // "W1AW,K8ABC" in the Callsign box: each is looked up and logged as its own contact
    bool several_calls();
    void show_calls();
    void render_calls();   // Station Information for several callsigns: each one's details as its lookup comes in
    void lookup_calls();
    std::map<Str, Row> calls_res_;   // their lookups, kept while they are typed and reused when they are logged
    std::set<Str> calls_busy_;
    int calls_timer_ = 0;
    void save_several();
    void log_several(long long token, const Row& res);
    long long add_contact(Row& q, bool warn = true);             // into the log, with the LAN and QRZ upload; 0 = kept for the server
    void fill_from_lookup(Row& q, const Row& res);
    struct Waiting { long long token; Row q; };
    std::vector<Waiting> waiting_;                                // being looked up, not in the log yet
    long long next_token_ = 1;
    void save_qso();
    void tab_move(const Str& key, int step);
    void focus_field(const Str& key);
    void time_click(const Str& key);
    void first_run_checks();
    void live_upload_changed();
    void show_shortcuts();

    // log list
    std::pair<Str, Params> filter_clause();
    void log_menu(int x, int y);
    void mark(const Str& field, const Str& date_field);
    void delete_selected();
    void edit_selected();
    std::vector<Row> qsos_for(const Str& which);

    // QRZ / import / export
    void configure_qrz();
    void open_qrz_page();
    void test_qrz();
    void upload_one(long long id);
    void import_qrz_logbook();
    void fill_country(std::vector<Row>& qsos);
    void import_adif();
    void export_adif(const Str& which);
    void export_csv();
    void backup_db();
    void update_data(StrVec which, const Str& fcc_zip = "");
    void import_fcc_file();
    void data_check();                   // the automatic update of every offline list, in the background (also when missed)
    void data_menu_checks();
    void set_data_schedule(const DataSchedule& d);
    // WSJT-X / JTDX link (wsjtx.cpp listens): contacts they log are logged here too
    void wsjtx_apply();                  // start or stop listening, from the settings
    void wsjtx_logged(Row q, const Str& app);
    Str wsjtx_call_;                     // the station last picked in WSJT-X
    // Settings > WSJT-X, "check the spots": what the stations picked there are spotted for
    void wsjtx_look(const Str& call);    // asks for its spots, then shows them on the form
    void wsjtx_show(const Str& call);
    void wsjtx_unshow();                 // takes out of the form what wsjtx_show put there
    void wsjtx_add_spots(Row& q, const std::vector<SpotFound>& found);   // into the contact to be logged
    std::map<Str, std::pair<double, std::vector<SpotFound>>> wsjtx_spots_;   // call -> when asked, what was found
    Str wsjtx_shown_;                    // the call the form shows them for
    Row wsjtx_put_;                      // box -> what was put in it; "tile" -> added to Comment
    std::map<Str, double> wsjtx_seen_;   // contacts already taken (WSJT-X sends each one twice)
    double data_retry_at_ = 0;
    void show_data_status();
    void map_current();
    long long last_logged_ = 0;   // the last contact logged on this computer since the start
    void map_log(const Str& which, bool paths = false);
    void on_exit();

    // rig
    void rig_update(double mhz, const Str& mode);
    void rig_meters(const Meters* m, std::optional<int> power);
    void rig_state(const Str& state, int n, const Str& msg);
    void reconnect_rig();
    void tune_rig(bool set_mode = true);
    void color_rig_label(COLORREF bg, COLORREF fg);
    std::shared_ptr<Rig> rig_;
    std::mutex rig_mx_;
    std::shared_ptr<std::atomic<bool>> rig_done_;
    std::shared_ptr<std::atomic<bool>> rig_stop_;
    std::shared_ptr<std::condition_variable> rig_cv_;
    int rig_gen_ = 0;
    Str rig_state_ = "ok";
    std::optional<std::pair<double, Str>> rig_last_;
    double rig_hold_ = 0;                // until then the form keeps its frequency while the rig changes over
    double peak_po_ = 0;
    Str last_pw_set_;

    // lookup state
    std::optional<Row> lookup_result_;
    std::map<Str, Str> autofill_;
    Str autofill_call_;   // whose details they are
    int lookup_timer_ = 0, lookup_seq_ = 0, refresh_timer_ = 0;
    Str pending_save_;
    bool busy_ = false;
    StrVec tab_seq_;
    HMENU menu_ = nullptr;
};

// dialogs (dialogs.cpp)
void open_qso_editor(App* app, long long id);
void open_settings_dialog(App* app, int tab);
void open_calculator(App* app);
void open_rig_panel(App* app);                              // rigpanel.cpp: the Rig Control window
void close_rig_panel();                                     // back to receive, and gone when this returns
void rig_panel_changed(App* app);                           // another radio may have been chosen
void rig_panel_receive();                                   // the connection is about to close: stop transmitting first
bool rig_panel_busy();                                      // transmitting, or saving or loading settings
bool rig_chosen(App* app, Str& kind, Str& model, int& power);   // the radio in the settings; false: none
void open_voice_key(App* app);                              // voicekey.cpp: recorded messages over the radio
void open_cw_keyer(App* app);                               // cwkeyer.cpp: CW messages and typing over the radio
void close_cw_decoder();
void open_cw_decoder(App* app);                             // cwdecode.cpp: reads CW from the radio's sound
// the open one of Voice Key and the CW Keyer (fkeys.h)
void close_keyer();                                         // back to receive, and gone when this returns
void keyer_receive();                                       // the connection is about to close: stop transmitting first
void keyer_typed();                                         // a callsign is being typed: no more repeats
bool keyer_stop();                                          // Esc; false: nothing was playing
bool keyer_sending();
Str voice_key_mode(const Str& mode);                        // the radio's mode without the data mode Voice Key chose for a while
void open_pota_export(App* app);
void open_sota_export(App* app);
void open_stats(App* app);
void open_qsl_card(App* app, std::vector<long long> ids);   // qsl.cpp
void open_spot_dialog(App* app, const std::vector<long long>& ids);   // spotpost.cpp
void spot_last_contact(App* app, long long mine);
void open_guide(const Str& topic = "");                    // guide.cpp; at a topic, by its title
void open_grid_update(App* app);
void fit_window(ui::Window* w);     // grow it (never shrink) so that everything in its root grid fits, then centre it on its owner
void open_wwff_export(App* app);
void open_tiles_export(App* app);
void open_wwff_match(App* app);     // Data > Fill in My WWFF from POTA parks                            // grids.cpp
void open_lookup_methods(App* app, ui::Window* owner);      // logtools.cpp
void open_bulk_update(App* app);
void open_fill_blanks(App* app);                            // fillblanks.cpp
void open_log_columns(App* app);                            // logtools.cpp: View > Log columns
struct LogColumn { Str key, head, title; int cap, least; };   // cap / least widths in 96-dpi px (0 = none)
const std::vector<LogColumn>& log_column_catalog();         // every column the log list can show
extern const char* DEFAULT_LOG_COLUMNS;
void open_solar(App* app);                                  // propwin.cpp: solar flux and band conditions
void open_time_stats(App* app);                             // timestats.cpp: contacts by time of day
void solar_now(std::function<void(const Str&)> got);         // propwin.cpp: "SFI 142, SN 96, A 8, K 2, ..."; "" if it cannot be had
void open_net_logs(App* app);                               // netlog.cpp: Tools > Net Logs
void flush_net_logs();                                      // what is typed there, into its database
void close_net_logs();
void open_bandplan(App* app);                               // propwin.cpp: graphical band plan
void open_hears(App* app);
void open_card_viewer(App* app);                             // cardview.cpp: QSL > eQSL Viewer (My QSL Cards)
void open_cards_folder(App* app);
void download_eqsl(App* app, ui::Window* parent);             // the eQSL.cc inbox into My QSL Cards
void upload_eqsl(App* app, const Str& which);                 // "selected" or "pending": the log to eQSL.cc
Str cards_dir(App* app);
void open_rf_exposure(App* app);                            // rfexposure.cpp: Tools > RF Exposure                                  // hears.cpp: who hears me map (PSKReporter, RBN)
struct FieldMapResult { std::map<Str, Str> mapping; bool skip = true, fill = true; };
std::optional<FieldMapResult> run_field_map(App* app, const Str& fname, int nrec, const std::vector<UnknownField>& unknown,
                                            const std::map<Str, Str>& saved);
