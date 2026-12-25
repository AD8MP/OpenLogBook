// The settings of a radio in a file, see rigfile.h. Lines of fields with a tab between them:
//   V  what is asked  name  number  text (hex)  shown        M  group  channel  bytes (hex) or "empty"  shown
// Only the numbers and texts come from the file; what is sent to the radio is made from the program's own tables.
#include "rigfile.h"
#include "bands.h"
#include <set>

static const char* const HEAD = "OpenLogBook radio settings\t1";

static Str hex(const Str& b) { Str s; for (unsigned char c : b) s += u::fmt("%02X", c); return s; }
static Str unhex(const Str& s) {
    Str b;
    if (s.size() % 2) throw CatError("The file is damaged");
    for (size_t i = 0; i < s.size(); i += 2) {
        if (!isxdigit((unsigned char)s[i]) || !isxdigit((unsigned char)s[i + 1])) throw CatError("The file is damaged");
        b += (char)std::stoi(s.substr(i, 2), nullptr, 16);
    }
    return b;
}
static Str plain(const Str& s) { Str t; for (unsigned char c : s) t += c < 32 ? ' ' : (char)c; return t; }
static Str shown(const RigMemory& m) {
    if (m.empty) return "(empty)";
    return u::trim(u::fmt("%.6f ", m.mhz) + m.mode + (m.data ? "-D " : " ") + m.filter + (m.split ? " split " : " ") + m.name);
}
bool rig_file_keeps(const RigItem& it) { return it.tab != "M" && !(it.flags & RigItem::RO); }

Str rig_identity(const RigCommands& c, Rig& r) {
    try {
        if (c.kind == "kenwood" || c.kind == "yaesu") return plain(u::trim(r.raw("ID;")));
        if (c.kind == "flrig") return plain(u::trim(r.raw("rig.get_xcvr")));
        if (c.kind == "rigctld") return plain(u::trim(r.raw("_")));
        if (c.kind == "icom" && (u::contains(c.model, "eneric") || u::contains(c.model, "ther"))) return hex(r.raw(Str("\x19\0", 2)));
    } catch (CatError&) {}
    return "";
}

Str rig_file_write(const RigCommands& c, const RigSnapshot& s) {
    Str o = Str(HEAD) + "\r\n";
    o += "Radio\t" + s.model + "\r\nKind\t" + s.kind + "\r\nIdentity\t" + s.id + "\r\nSaved\t" + s.saved + "\r\nFrequency\t" + u::fmt("%.6f", s.mhz) + "\r\nMode\t" + s.mode + "\r\n";
    for (auto& [i, v] : s.vals) {
        const RigItem& it = c.items[i];
        o += "V\t" + it.get + "\t" + it.name + "\t" + std::to_string(v.n) + "\t" + hex(v.text) + "\t" + plain(c.show(it, v, s.mode)) + "\r\n";
    }
    for (auto& [k, m] : s.mems)
        o += u::fmt("M\t%d\t%d\t", k.first, k.second) + (m.empty ? "empty" : m.raw.empty() ? "-" : hex(m.raw)) + "\t" + plain(shown(m)) + "\r\n";
    return o + "End\r\n";
}

RigSnapshot rig_file_read(const RigCommands& c, const Str& text) {
    RigSnapshot s;
    bool head = false, end = false;
    for (auto& l0 : u::split(text, '\n')) {
        Str l = l0;
        while (!l.empty() && l.back() == '\r') l.pop_back();
        if (!head) {
            if (l != HEAD) throw CatError(u::starts(l, "OpenLogBook radio settings\t") ? "This file was made by a newer OpenLogBook" : "This is not a file with radio settings");
            head = true;
            continue;
        }
        if (l == "End") { end = true; break; }
        auto f = u::split(l, '\t');
        if (f.size() < 2) continue;
        if (f[0] == "Radio") s.model = f[1];
        else if (f[0] == "Kind") {
            s.kind = f[1];
            if (s.model != c.model || s.kind != c.kind) throw CatError("This file is from another radio: " + s.model + ".\n\nThe radio in Settings is " + c.model + ". A file is only loaded into the same model, because the numbers of the settings mean other things on another one");
        }
        else if (f[0] == "Identity") s.id = f[1];
        else if (f[0] == "Saved") s.saved = f[1];
        else if (f[0] == "Frequency") s.mhz = u::to_double(f[1]).value_or(0);
        else if (f[0] == "Mode") s.mode = f[1];
        else if (f[0] == "V") {
            auto n = f.size() >= 5 ? u::to_int(f[3]) : std::nullopt;
            if (!n || *n < -1000000 || *n > 1000000) throw CatError("The file is damaged");
            RigValue v;
            v.n = (int)*n;
            v.text = unhex(f[4]);
            for (size_t i = 0; i < c.items.size(); i++) if (c.items[i].get == f[1] && c.items[i].name == f[2] && rig_file_keeps(c.items[i])) { s.vals[(int)i] = v; break; }
        } else if (f[0] == "M") {
            auto g = f.size() >= 4 ? u::to_int(f[1]) : std::nullopt, ch = f.size() >= 4 ? u::to_int(f[2]) : std::nullopt;
            if (!g || !ch) throw CatError("The file is damaged");
            if (*g < 0 || *g >= std::max(1, c.mem_groups) || *ch < c.mem_lo || *ch > c.mem_hi) continue;
            RigMemory m;
            m.ch = (int)*ch;
            if (f[3] == "-") { m.empty = false; if (f.size() > 4) m.name = f[4]; }
            else if (f[3] != "empty") m = c.memory_from(m.ch, unhex(f[3]));
            s.mems[{(int)*g, m.ch}] = m;
        }
    }
    if (!head) throw CatError("This is not a file with radio settings");
    if (!end || s.kind.empty()) throw CatError("The file is not complete");
    return s;
}

RigDiff rig_file_diff(const RigCommands& c, const RigSnapshot& file, const RigSnapshot& now) {
    static const std::set<Str> BY_MODE = {"AGC", "AGC time", "Filter width", "Filter shape", "Passband tuning 1", "Passband tuning 2", "IF shift", "Preamp", "Attenuator", "Antenna", "RX antenna", "TX bandwidth"};
    static const std::map<Str, Str> TAB = {{"R", "Receive"}, {"T", "Transmit"}, {"C", "CW and tones"}, {"S", "Scope"}, {"U", "Settings"}};
    bool elsewhere = file.mode != now.mode || freq_to_band(file.mhz) != freq_to_band(now.mhz);
    RigDiff d;
    for (auto& [i, v] : file.vals) {
        const RigItem& it = c.items[i];
        if (it.enc == "date" || it.enc == "time") continue;   // an old time is never wanted
        auto w = now.vals.find(i);
        if (w == now.vals.end()) { d.absent++; continue; }
        if (it.is_text() ? u::trim(v.text) == u::trim(w->second.text) : v.n == w->second.n) continue;
        if (it.flags & RigItem::LOCK) { d.locked++; continue; }
        RigChange x;
        x.item = i;
        x.v = v;
        x.section = TAB.count(it.tab) ? TAB.at(it.tab) : it.tab;
        if (!it.group.empty()) x.section += ": " + it.group;
        x.name = it.name;
        x.now = c.show(it, w->second, now.mode);
        x.file = c.show(it, v, file.mode);
        if (it.name == "Antenna tuner") {   // tuning transmits
            bool known = false;
            for (auto& q : it.choices) known |= q.first == v.n && q.second != "Tuning";
            if (!known) { d.absent++; continue; }
        }
        if (it.is_text()) { try { c.parse(it, v.text); } catch (CatError&) { d.absent++; continue; } }
        else {
            bool in = v.n >= it.lo && v.n <= it.hi;
            for (auto& q : it.choices) in |= q.first == v.n;
            if (!in) { d.absent++; continue; }
        }
        if (it.name == "VOX" && v.n) { x.on = false; x.note = "Sound at the microphone would transmit"; }
        else if (elsewhere && BY_MODE.count(it.name)) { x.on = false; x.note = "Belongs to the band and mode"; }
        d.changes.push_back(x);
    }
    for (auto& [k, m] : file.mems) {
        auto w = now.mems.find(k);
        if (w == now.mems.end()) { d.absent++; continue; }
        bool same = c.mem_write ? m.empty == w->second.empty && m.raw == w->second.raw : (m.empty ? "(empty)" : m.name) == shown(w->second);
        if (same) continue;
        if (!c.mem_write) { d.mems_fixed++; continue; }
        if (m.empty && c.memory_name(k.second)[0] == 'P') { d.absent++; continue; }
        RigChange x;
        x.group = k.first;
        x.ch = k.second;
        x.m = m;
        x.section = c.mem_groups ? u::fmt("Memories: group %d", k.first + (u::contains(c.model, "9700") ? 1 : 0)) : "Memories";
        x.name = "Memory " + c.memory_name(k.second);
        x.now = shown(w->second);
        x.file = shown(m);
        if (m.empty) x.note = "Clears this memory";
        d.changes.push_back(x);
    }
    return d;
}
