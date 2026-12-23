// The module's side of the link with OpenLogBook (contest_api.h), as C++.
#pragma once
#include "contest_api.h"
#include "../../src/ui.h"
#include "../../src/bands.h"
#include <stdexcept>

using Settings = std::map<Str, Str>;

namespace host {
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };
struct Offline : Error { using Error::Error; };   // shared log: the server cannot be reached

extern Settings settings;        // this contest's own, and a few of the station's (see contest_api.h); kept up to date
void save(const Settings& v);
Str program();                   // "OpenLogBook 1.65.0"
Str version();                   // this module's, from its MODULE_VERSION resource
HWND window();                   // the main window
Str form(const Str& key);        // a box of the New Contact form
void status(const Str& text);
std::vector<Row> previous(const Str& call);
Row country(const Str& call);    // of a callsign: country, dxcc, cont and prefix; empty when not known
void lookup(const Str& call, std::function<void(const Row&)> done);
void map(const std::vector<Row>& rows, const Str& title);
void export_adif(const std::vector<Row>& rows, const Str& path);
void copy_main(const std::vector<Row>& rows, std::function<void(int added, int dupes)> done);
bool server_lost();              // the log is on another computer, which cannot be reached now

// a log of this contest, data\contests\<name>.db. Every change can be undone.
class Log {
public:
    explicit Log(const Str& name);
    ~Log();
    Log(const Log&) = delete;
    std::vector<Row> rows();     // newest first
    std::optional<Row> get(long long id);
    void add(const Row& q);
    void update(long long id, const Row& q, const Str& label);
    void remove(const std::vector<long long>& ids, const Str& label);
    Str undo();                  // what was undone, "" if nothing
    Str undo_label();            // what undo() would undo
private:
    Str name_;
};
}  // namespace host

// what a contest supplies (one per module)
struct ContestModule {
    Str prefix;                                        // of its settings, such as "wfd_"
    std::function<void()> open;                        // show its window, or bring it to the front
    std::function<void()> settings_changed;            // host::settings is already up to date
    std::function<void(const Str& log)> log_changed;   // on another computer
    struct When { Str name; int64_t start, end; Str due; };
    std::function<std::vector<When>(int year)> dates;  // the events that start in that year, for the contest calendar
};
ContestModule contest_module();   // written by the contest
