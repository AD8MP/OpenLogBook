// The settings of a radio in a file: what was read from it, as text, and what differs from the radio now.
#pragma once
#include "rigctl.h"

struct RigSnapshot {
    Str kind, model, id, saved, mode;
    double mhz = 0;
    std::map<int, RigValue> vals;                       // by the number of the item in RigCommands::items
    std::map<std::pair<int, int>, RigMemory> mems;      // by group and channel
};
struct RigChange {   // one thing the file has otherwise than the radio
    int item = -1;                                      // -1: a memory
    int group = 0, ch = 0;
    Str section, name, now, file, note;
    bool on = true;                                     // proposed
    RigValue v;
    RigMemory m;
};
struct RigDiff {
    std::vector<RigChange> changes;
    int locked = 0;                                     // differ, but could cut the connection
    int absent = 0;                                     // the radio does not tell them now
    int mems_fixed = 0;                                 // memories that differ on a radio whose memories are not written from here
};
Str rig_identity(const RigCommands& c, Rig& r);         // what the radio calls itself, "" = not known
Str rig_file_write(const RigCommands& c, const RigSnapshot& s);
RigSnapshot rig_file_read(const RigCommands& c, const Str& text);   // throws a CatError that says what is wrong
RigDiff rig_file_diff(const RigCommands& c, const RigSnapshot& file, const RigSnapshot& now);
bool rig_file_keeps(const RigItem& it);                 // belongs in the file
