// The link between OpenLogBook and a contest module (contest\<name of the contest>.dll beside openlogbook.exe).
// Plain C, text in UTF-8, arguments and results in JSON: a module and a program built at different times or with
// different compilers can work together. Nothing here is ever changed or removed, only added, with a higher number.
//
// OpenLogBook lists the .dll files of the contest folder in its Contest menu under their file names. When one is chosen it
// loads the file, calls olb_contest(), start() once, and open() each time. Everything runs on the program's UI thread.
#pragma once
#include <windows.h>
#include <stddef.h>

#define OLB_CONTEST_API 2

// a result handed back: copy it, it is gone after the call
typedef void (*OlbOut)(void* ctx, const char* data, size_t len);

enum { OLB_OK = 0, OLB_ERROR = 1 /* the result is the message */, OLB_OFFLINE = 2 /* shared log: server not reachable */, OLB_UNKNOWN = 3 };

struct OlbHost {
    int api;        // what this OpenLogBook offers
    HWND window;    // its main window
    // op, args -> result (each {} is a JSON object, a row is {"call": "W1AW", ...} with the names of the log's columns):
    //   app          {}                        {name, version}
    //   settings     {prefix}                  the settings that start with prefix (such as "wfd_"), and station_callsign,
    //                                          my_name, my_state, my_gridsquare, tx_pwr, op_initials
    //   set_settings {prefix, values}          only names that start with prefix, and op_initials
    //   form         {key}                     {value}: a box of the New Contact form (freq and mode follow the radio)
    //   status       {text}                    the main window's status line
    //   previous     {call}                    [rows]: contacts with this station in the main log, newest first
    //   country      {call}                    {country, dxcc, cont, prefix}, empty if not known (since OpenLogBook 1.67.0, api 2)
    //   lookup       {call, id}                later an event {event: "reply", id, row}
    //   map          {title, rows}             the world map
    //   outline      {name}                    outline of a country, state or province: "lon lat lon lat ...;lon lat ..."
    //   net          {}                        {remote, online}: this computer uses a log on another one, and it is reachable
    //   log_open     {log}                     opens or makes data\contests\<log>.db (letters, digits and -), shared on the network
    //   log_close    {log}
    //   log_rows     {log}                     [rows], newest first
    //   log_get      {log, id}                 the row, or null
    //   log_add      {log, row}
    //   log_update   {log, id, row, label}     with an undo step
    //   log_delete   {log, ids, label}         with an undo step
    //   log_undo     {log}                     {label}: what was undone, "" if nothing
    //   log_undo_label {log}                   {label}: what log_undo would undo
    //   export_adif  {path, rows}
    //   copy_main    {rows, id}                into the main log without the ones already there; later {event: "reply", id, added,
    //                                          dupes} or {event: "reply", id, error}
    int (*call)(const struct OlbHost* self, const char* op, const char* args, OlbOut out, void* ctx);
};

struct OlbContest {
    int api;                                  // the lowest OLB_CONTEST_API it can work with
    int (*start)(const struct OlbHost* host);   // 0 = could not start
    void (*open)(void);                       // show the contest's window
    int (*translate)(MSG* m);                 // a message for one of the module's windows: 1 = dealt with (Tab, Enter, Esc...)
    // {event: "settings"}  {event: "theme", name}  {event: "log", log} (changed on another computer)  {event: "reply", id, ...}
    void (*event)(const char* json);
};

// A module may also export olb_dates: the times of its events that start in a year, for OpenLogBook's contest calendar (since
// 1.69.0). It is called without start(). The result is [{name, start, end, due}]: start and end are UTC in seconds since 1970 (the
// last second of the event), due is text; [] when the dates of that year are not known.
typedef void (*OlbDatesFn)(int year, OlbOut out, void* ctx);

// the one function a module must export. Its resources (RCDATA): MODULE_VERSION, such as 1.0.0, and GUIDE, topics for Help > User's Guide.
typedef const struct OlbContest* (*OlbContestFn)(void);
