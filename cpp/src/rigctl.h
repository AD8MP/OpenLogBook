// What a radio lets the computer read and set, as data: the Rig Control window (rigpanel.cpp) is built from it.
#pragma once
#include "cat.h"

struct RigItem {
    enum Flag { RO = 1, LOCK = 2, KEEP = 4 };   // only shown; shown, but not changed from here; the rest of the answer is sent back
    Str tab;                 // R receive, T transmit, C CW and tones, M meter, S scope, U setup (the radio's own menu)
    Str group, name;
    Str get;                 // what is asked: bytes in hex (Icom), text without ";" (Kenwood, Yaesu), "l NAME" / "u NAME" (rigctld), a method (flrig)
    Str enc;                 // how the value is written, see rigctl.cpp
    int lo = 0, hi = 0;
    Str scale;               // how it is shown
    std::vector<std::pair<int, Str>> choices;
    int flags = 0;
    int width = 0;           // digits of the value (0 = as many as in the answer)
    bool is_text() const;
    bool is_switch() const { return choices.size() == 2 && choices[0].second == "Off" && choices[1].second == "On"; }
};
struct RigValue {
    int n = 0;
    Str text;                // for the text kinds
    Str tail;                // what followed the value in the answer
    int width = 0;
};
struct RigMemory { int ch = 0; bool empty = true; double mhz = 0; Str mode, filter, name; bool data = false, split = false; Str raw; };

class RigCommands {
public:
    RigCommands(const Str& model, const Str& kind, int max_power);
    Str kind, model;
    int max_power = 100;
    std::vector<RigItem> items;
    StrVec modes, bands;                          // what the mode and band boxes offer
    bool scope = false;                           // sends its spectrum scope
    int mem_lo = 0, mem_hi = 0, mem_groups = 0;   // 0, 0: no memories known
    bool mem_write = false;
    bool has_cw = false, has_tune = false, has_filter = false;

    std::optional<RigValue> read(Rig& r, const RigItem& it) const;          // none: the radio does not know it. Throws when it does not answer
    void write(Rig& r, const RigItem& it, const RigValue& v, const std::optional<RigValue>& was) const;
    Str show(const RigItem& it, const RigValue& v, const Str& mode = "") const;
    RigValue parse(const RigItem& it, const Str& typed) const;              // throws a CatError saying what is expected
    Str hint(const RigItem& it) const;

    void ptt(Rig& r, bool on) const;
    // Voice Key: sound of the computer over the radio
    bool voice_mode(const Str& mode) const;       // SSB, AM or FM, also as a data mode
    bool needs_data(const Str& mode) const;       // the computer's sound goes out in the data mode that belongs to it
    void computer_sound(Rig& r, const Str& mode, int filter, bool on) const;   // to that data mode, or back to mode
    Str sound_input(Rig& r, bool data) const;     // which inputs the radio's menu sends, as "MIC and USB"; empty: not known
    Str sound_item(bool data) const;              // the name of that menu item
    void send_sound(Rig& r, bool on) const;       // ptt for the computer's sound
    void tune(Rig& r) const;
    void send_cw(Rig& r, const Str& text) const;  // empty: stop
    void power_off(Rig& r) const;
    void vfo(Rig& r, const Str& what) const;      // "A", "B", "A=B", "A/B"
    bool has_vfo(const Str& what) const;
    double other_vfo(Rig& r) const;               // MHz, 0 = not known
    void band(Rig& r, const Str& band) const;     // where the radio was last on that band, if it says
    void set_mode(Rig& r, const Str& mode, int filter) const;
    std::pair<Str, int> get_mode(Rig& r) const;   // the mode, and the filter (0 = not known)

    std::optional<RigMemory> read_memory(Rig& r, int group, int ch) const;  // none: the radio has no such channel
    void write_memory(Rig& r, int group, const RigMemory& m, const RigMemory& was) const;
    void clear_memory(Rig& r, int group, int ch) const;
    RigMemory memory_from(int ch, const Str& raw) const;                    // Icom: from the bytes the radio sent
    void restore_memory(Rig& r, int group, int ch, const Str& raw) const;   // those bytes back, throws when they cannot be right
    Str memory_name(int ch) const;

    Str typed(Rig& r, const Str& text) const;     // a command typed by hand, and its answer
    bool transmits(const Str& text) const;        // would it put the radio on the air
private:
    Str memfmt_;
    void add(const Str& table);
    void limit();                                 // to what the model has
    Str bytes(const Str& hex) const;
};
Str rig_hex(const Str& bytes);
double rig_mhz(const RigCommands& c, Rig& r);
bool rig_sends(const RigCommands& c, Rig& r);              // on the air; false also when it cannot tell

struct RigModelData { const char *radio, *memfmt; int mem_lo, mem_hi, mem_groups; bool scope; const char *ants, *menu; };
extern const std::vector<RigModelData> RIG_MODEL_DATA;    // rigdata_gen.cpp
extern const char* const IC7300MK2_MENU;                  // rigdata.cpp
