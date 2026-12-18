// WSJT-X / JTDX link: listens for their UDP messages (port 2237 by default, or a multicast group).
// "QSO logged" and "Logged ADIF" give finished contacts; "Status" tells which station is picked and the dial frequency.
#pragma once
#include "util.h"

namespace wsjtx {
struct Status {
    Str app;            // "WSJT-X", "JTDX", ... (the id it sends)
    double dial_mhz = 0;
    Str mode, dx_call, dx_grid, de_call;
    bool transmitting = false;
};
struct Hooks {          // called on the UI thread
    std::function<void(const Status&)> status;
    std::function<void(const Row& qso, const Str& app)> logged;
    std::function<void(const Str& msg)> state;   // "" = listening, else a problem
};
void start(const Str& addr, int port, Hooks h);   // addr: 127.0.0.1 / 0.0.0.0, or a multicast group such as 224.0.0.1
void stop();
bool running();
Str last_heard();                                 // the app last heard from, "" if none yet

// The decoding, for tests: one datagram -> what it says (type 1 status, 5 / 12 logged). false if not a WSJT-X message.
bool parse(const Str& data, int& type, Status& st, Row& qso, Str& app);
}
