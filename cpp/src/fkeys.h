// F1 to F12 belong to the open keyer, Voice Key or the CW Keyer, in every window of OpenLogBook. Only one of the two is open.
#pragma once
#include "ui.h"
class App;

struct Keyer {
    virtual ~Keyer() {}
    virtual void press(int message) = 0;           // F1 to F10: over the radio; the same key again stops it
    virtual void press_listen(int message) = 0;    // with Ctrl: on this computer only
    virtual void toggle_repeat() = 0;              // F12
    virtual void talk(bool) {}                     // F11, down and up
    virtual void typed() = 0;                      // a callsign is being typed: no more repeats
    virtual void stop_now() = 0;                   // Esc
    virtual bool sending() const = 0;
    virtual void receive() = 0;                    // the connection is about to close: back when nothing is transmitted any more
    virtual void leave() = 0;                      // closes its window
};
extern Keyer* keyer;                               // voicekey.cpp; none: the F keys do their usual work
void keyer_opens(App* app, Keyer* k);              // closes the other one first
void keyer_closed(App* app, Keyer* k);
