// CW Keyer: ten messages and typed text in CW. The radio forms the letters itself; with Farnsworth spacing, and for typed text, the
// computer gives it one letter after the other at the right time. Practice plays the same code on this computer's speaker.
#include "app.h"
#include "paintbox.h"
#include "rigctl.h"
#include "sound.h"
#include "cwcode.h"
#include "fkeys.h"

using namespace ui;
using namespace Gdiplus;

namespace {
const int MESSAGES = 10, SLOWEST = 5, FASTEST = 48;
double repeat_limit() {   // seconds; a test may ask for less, never for more
    const char* e = getenv("HAMLOG_VOICE_LIMIT_SECONDS");
    double v = e ? atof(e) : 0;
    return v > 0 && v < 600 ? v : 600;
}
struct Oops : std::runtime_error { using std::runtime_error::runtime_error; };

enum Act { IDLE, SEND, PAUSE, TYPE };
struct Job {
    std::atomic<int> act{IDLE}, pause{0}, count{0}, shown{0};     // shown: letters of the text that are sent
    std::atomic<bool> stop{false}, last{false}, done{false};
    std::atomic<double> at{0}, len{0};
    bool radio = false;                                           // on the air, otherwise the speaker
    int message = 0;                                              // 0: typed text
    Str text;                                                     // the message
    std::mutex mx;
    Str queue, sent, result;                                      // typed and not sent yet; sent; how it ended
    int popped = 0;                                               // letters taken from the queue that the box still shows
    bool bad = false;
    void say(const Str& s, bool wrong = false) { std::lock_guard<std::mutex> g(mx); result = s; bad = wrong; }
};
struct Way {   // where to, and how
    std::shared_ptr<RigCommands> cmds;
    std::function<std::shared_ptr<Rig>()> get;
    snd::Device out;
    double wpm = 20, overall = 0, hz = 600, volume = 0.5;
};

class CwAir {   // the radio, sending CW; what was changed on it is put back
public:
    CwAir(const Way& w, Job& j) : w_(w), j_(j), c_(*w.cmds) {}
    ~CwAir() { end(true); }
    double wpm = 20, mhz = 0;                                     // the speed it really has
    Str mode;
    int late = 0;                                                 // letters that came too late
    std::shared_ptr<Rig> rig() { auto r = w_.get(); if (!r) throw Oops("The connection to the radio broke."); return r; }
    void begin() {
        auto r = rig();
        const double t0 = u::mono_seconds();                      // break-in holds the transmitter for a moment after the last message
        while (rig_sends(c_, *r)) { if (u::mono_seconds() - t0 > 1.5 || j_.stop) throw Oops("The radio is transmitting already."); Sleep(30); }
        mode = c_.get_mode(*r).first;
        if (!u::starts(u::upper(mode), "CW")) throw Oops("The radio is in " + mode + ". Choose CW first.");
        mhz = rig_mhz(c_, *r);
        wpm = w_.wpm;
        bool can_break = false, off = true;
        for (auto& it : c_.items) {
            try {
                if (it.name == "Key speed") {
                    auto v = c_.read(*r, it);
                    if (!v) continue;
                    RigValue n = *v;
                    n.n = it.scale == "wpm" ? (int)std::lround((w_.wpm - 6) * 255 / 42) : (int)std::lround(w_.wpm);
                    n.n = std::clamp(n.n, it.lo, it.hi);
                    wpm = it.scale == "wpm" ? 6 + n.n * 42 / 255.0 : n.n;
                    if (n.n != v->n) { c_.write(*r, it, n, v); speed_ = &it; was_ = *v; now_ = n; }
                } else if (it.name == "Break-in" || it.name == "Semi break-in" || it.name == "Full break-in") {
                    auto v = c_.read(*r, it);
                    if (!v) continue;
                    can_break = true;
                    if (v->n) off = false;
                }
            } catch (CatError& e) { if (!u::contains(e.what(), "NG") && !u::contains(e.what(), "refused")) throw; }
        }
        if (j_.stop) return;
        began_ = true;
        if (can_break && off) { keyed_ = true; c_.ptt(*r, true); Sleep(120); }   // without break-in the radio only sends while it transmits
    }
    void send(const Str& t, double busy) {                        // busy: seconds it takes, in which nobody else asks the radio
        auto r = rig();
        r->quiet = u::mono_seconds() + busy;
        const Str s = u::replace_all(t, "*", c_.kind == "icom" ? "^SK" : u::contains(c_.model, "Elecraft") ? "*" : "SK");
        const double t0 = u::mono_seconds();
        for (;;) {
            try { c_.send_cw(*r, s); return; }
            catch (CatError& e) { if (!u::contains(e.what(), "NG") || u::mono_seconds() - t0 > 1 || j_.stop) throw; }   // it is not done with the last ones
            Sleep(20);
        }
    }
    void end(bool now) {                                          // now: stop in the middle
        if (!began_ && !speed_) return;
        const double t0 = u::mono_seconds();
        while (u::mono_seconds() - t0 < 60) {
            try {
                if (auto r = w_.get()) {
                    if (began_ && now) c_.send_cw(*r, "");
                    began_ = false;
                    if (keyed_) { c_.ptt(*r, false); keyed_ = false; }
                    if (speed_) {                                 // unless it was turned at the radio meanwhile
                        auto v = c_.read(*r, *speed_);
                        if (v && std::abs(v->n - now_.n) <= 1) c_.write(*r, *speed_, was_, v);
                        speed_ = nullptr;
                    }
                    r->quiet = 0;
                    return;
                }
            } catch (std::exception&) {}
            j_.say("The connection to the radio broke. Look at the radio: stop it there if it still transmits.", true);
            now = true;
            Sleep(200);
        }
        began_ = keyed_ = false;
        speed_ = nullptr;
    }
private:
    const Way& w_;
    Job& j_;
    const RigCommands& c_;
    const RigItem* speed_ = nullptr;
    RigValue was_, now_;
    bool began_ = false, keyed_ = false;
};
struct Piece { Str text; double at, len; size_t first, count; };  // sent to the radio in one go
std::vector<Piece> pieces(const Str& text, const cw::Timing& t, bool single, size_t most) {
    std::vector<Piece> v;
    double whole = 0;
    auto p = cw::place(text, t, &whole);
    std::vector<size_t> ends;                                     // where words end
    for (size_t i = 0; i < p.size(); i++) if (i + 1 == p.size() || p[i + 1].at - (p[i].at + p[i].len) > (t.letter + t.word) / 2) ends.push_back(i);
    for (size_t i = 0; i < p.size();) {
        size_t last = i;
        if (!single) {
            size_t spaces = 0;
            for (size_t e : ends) {
                if (e < i) continue;
                if (e - i + 1 + spaces > most) break;
                last = e;
                spaces++;
            }
            if (spaces == 0) last = std::min(p.size() - 1, i + most - 1);   // one very long word
        }
        Str s;
        for (size_t k = i; k <= last; k++) {
            s += p[k].c;
            if (k < last && std::binary_search(ends.begin(), ends.end(), k)) s += ' ';
        }
        v.push_back({s, p[i].at, p[last].at + p[last].len - p[i].at, i, last - i + 1});
        i = last + 1;
    }
    return v;
}
const char* UNEVEN = " The gaps were not even: this computer or the connection to the radio is too slow at times. Close other programs, or the scope in Rig Control.";

void send_message(const std::shared_ptr<Job>& j, const Way& w) {
    std::unique_ptr<CwAir> air;
    int late = 0;
    try {
        const bool farnsworth = w.overall > 0 && w.overall < w.wpm;
        const double began = u::mono_seconds();
        double mhz = 0;
        Str mode;
        for (;;) {
            j->act = SEND;
            j->shown = 0;
            Str why;
            if (j->radio) {
                air = std::make_unique<CwAir>(w, *j);
                air->begin();
                if (!mhz) { mhz = air->mhz; mode = air->mode; }
            }
            const double wpm = air ? air->wpm : w.wpm;
            const cw::Timing t = cw::timing(wpm, w.overall);
            double whole = 0;
            const auto letters = cw::place(j->text, t, &whole);
            j->len = whole;
            j->count++;
            std::unique_ptr<snd::Player> p;
            snd::Samples s;
            if (!air) { s = cw::sound(j->text, t, w.hz, snd::RATE, w.volume); p = std::make_unique<snd::Player>(w.out, s, snd::RATE); p->start(); }
            const double t0 = u::mono_seconds();
            auto show = [&](double at) {
                j->at = std::min(at, whole);
                size_t n = 0;
                while (n < letters.size() && letters[n].at + letters[n].len <= at) n++;
                j->shown = (int)n;
            };
            if (air) {
                const auto v = pieces(j->text, t, farnsworth, w.cmds->kind == "icom" ? 30 : 24);
                double asked = t0;
                for (size_t i = 0; i < v.size() && !j->stop && why.empty(); i++) {
                    while (!j->stop && u::mono_seconds() < t0 + v[i].at) { show(u::mono_seconds() - t0); Sleep(t0 + v[i].at - u::mono_seconds() > 0.02 ? 10 : 1); }
                    if (j->stop) break;
                    if (u::mono_seconds() - (t0 + v[i].at) > std::max(0.03, t.letter * 0.25)) late++;
                    try { air->send(v[i].text, v[i].len + t.word + 0.3); }
                    catch (CatError& e) { if (i || !u::contains(e.what(), "NG")) throw; throw Oops("This radio does not take CW text from a computer. Tick Practice to hear the code here."); }
                    const double end = v[i].at + v[i].len;
                    while (!j->stop && why.empty() && u::mono_seconds() < t0 + end) {
                        const double now = u::mono_seconds();
                        show(now - t0);
                        if (now - asked > 0.7 && (t0 + end - now > 0.15 || v[i].len < 0.15)) {   // turned to another frequency meanwhile?
                            asked = now;
                            if (std::fabs(rig_mhz(*w.cmds, *air->rig()) - air->mhz) > 5e-6) why = "Stopped: the frequency was changed.";
                        }
                        Sleep(5);
                    }
                }
                if (!j->stop && why.empty()) Sleep(100);
                show(j->stop ? j->at.load() : whole);
                air->end(j->stop || !why.empty());
                air.reset();
            } else {
                while (!j->stop && !p->done()) { show((double)p->at() / snd::RATE); Sleep(10); }
                p.reset();
            }
            if (!why.empty()) { j->say(why); break; }
            if (j->stop) { j->say("Stopped."); break; }
            if (!j->pause) { j->say(j->radio ? Str("Sent.") + (late > 2 ? UNEVEN : "") : "Played on this computer. Nothing was transmitted.", late > 2); break; }
            if (j->last) { j->say("Repeating stopped: a callsign is being typed."); break; }
            j->act = PAUSE;
            j->at = 0;
            const double p0 = u::mono_seconds();
            double asked = p0 + 0.6;                              // break-in: it may still hold the transmitter for a moment
            while (!j->stop && !j->last && why.empty() && j->pause && u::mono_seconds() - p0 < j->pause) {
                j->len = j->pause;
                j->at = u::mono_seconds() - p0;
                if (u::mono_seconds() - began > repeat_limit()) { why = "Repeating stopped: the time limit was reached."; break; }
                if (j->radio && u::mono_seconds() - asked > 0.3) {
                    auto r = w.get();
                    if (!r) throw Oops("Repeating stopped: the connection to the radio broke.");
                    if (u::mono_seconds() - p0 > 1.5 && rig_sends(*w.cmds, *r)) why = "Repeating stopped: the radio was keyed.";
                    else if (std::fabs(rig_mhz(*w.cmds, *r) - mhz) > 5e-6) why = "Repeating stopped: the frequency was changed.";
                    else if (w.cmds->get_mode(*r).first != mode) why = "Repeating stopped: the mode was changed.";
                    asked = u::mono_seconds();
                }
                Sleep(15);
            }
            if (j->stop) { j->say("Stopped."); break; }
            if (j->last) { j->say("Repeating stopped: a callsign is being typed."); break; }
            if (!why.empty()) { j->say(why); break; }
            if (!j->pause) { j->say("Repeat is off."); break; }
        }
    } catch (std::exception& e) { j->say(e.what(), true); }
}
void send_typed(const std::shared_ptr<Job>& j, const Way& w) {
    std::unique_ptr<CwAir> air;
    std::unique_ptr<snd::Stream> out;
    int late = 0;
    try {
        if (j->radio) { air = std::make_unique<CwAir>(w, *j); air->begin(); }
        else out = std::make_unique<snd::Stream>(w.out, snd::RATE, 10, 40);
        const cw::Timing t = cw::timing(air ? air->wpm : w.wpm, w.overall);
        j->act = TYPE;
        double free = u::mono_seconds();                          // when the last letter and the gap after it are over
        bool first = true;
        while (!j->stop) {
            char c = 0;
            const double now = u::mono_seconds();
            if (now >= free - (out ? 0.05 : 0)) {
                std::lock_guard<std::mutex> g(j->mx);
                if (!j->queue.empty()) { c = j->queue[0]; j->queue.erase(0, 1); j->popped++; j->sent += c; if (j->sent.size() > 400) j->sent.erase(0, 200); }
            }
            if (!c) { if (now - free > 3) break; Sleep(now < free - 0.03 ? 10 : 2); continue; }
            if (c == ' ') { if (!first) free = std::max(free, now - (t.word - t.letter)) + t.word - t.letter; continue; }
            const double len = cw::letter_secs(c, t.dit), at = std::max(free, now);
            if (!first && at - free > 0.03 && at - free < t.letter) late++;
            if (air) air->send(Str(1, c), len + t.word + 0.3);
            else {
                snd::Samples s;
                double x = std::max(0.0, at - now);
                for (const char* q = cw::pattern(c); *q; q++) { cw::tone(s, (size_t)(x * snd::RATE), (*q == '-' ? 3 : 1) * t.dit, w.hz, snd::RATE, w.volume); x += (*q == '-' ? 4 : 2) * t.dit; }
                s.resize(s.size() + snd::RATE / 50);
                out->put(s.data(), s.size());
                out->flush();
            }
            free = at + len + t.letter;
            first = false;
        }
        if (air) air->end(j->stop);
        j->say(j->stop ? "Stopped." : late > 5 && air ? Str("Sent.") + UNEVEN : Str(j->radio ? "Sent." : "Played on this computer. Nothing was transmitted."), late > 5 && air);
    } catch (std::exception& e) { j->say(e.what(), true); }
}

// ---------------------------------------------------------------- the window
class CwKeyer;
CwKeyer* g_win = nullptr;
struct Word { const char *name, *what; };
const Word WORDS[] = {{"{MYCALL}", "your callsign"}, {"{CALL}", "the callsign on the form"}, {"{RST}", "RST Sent on the form"}, {"{NAME}", "the first name on the form"},
                      {"{NR}", "Exch Sent on the form"}, {"{MYNAME}", "your first name, from the settings"}, {"{GRID}", "your grid, from the settings"}, {"{PARK}", "My POTA park(s) on the form"},
                      {"<AR>", "end of message, as one sign"}, {"<BT>", "break, as one sign"}, {"<KN>", "only you, go ahead, as one sign"}, {"<SK>", "end of contact, as one sign"}};
const char* const EXAMPLES[MESSAGES] = {"CQ CQ CQ DE {MYCALL} {MYCALL} {MYCALL} K", "{CALL} DE {MYCALL} = TNX FER CALL = UR RST {RST} {RST} = NAME {MYNAME} {MYNAME} = HW? {CALL} DE {MYCALL} <KN>",
                                        "{CALL} DE {MYCALL} = TNX FER QSO ES 73 <SK>", "{MYCALL}", "{CALL} DE {MYCALL}", "QRZ? DE {MYCALL} K", "AGN?", "{CALL} {RST} {NR}", "TU 73", ""};

class CwKeyer : public Window, public Keyer {
public:
    explicit CwKeyer(App* app) : app_(app) {
        g_win = this;
        create("CW Keyer", 780, 640, nullptr, true, false, 700, 600);
        root.margin = S(10);
        root.vgap = S(5);
        root.col_weight(0, 1);
        Grid* d = root.add_grid(0, 0, EW);
        d->hgap = S(8);
        d->vgap = S(3);
        d->col_weight(1, 1);
        const int lw = text_w("Overall speed") + S(8);
        auto slide = [&](int row, const Str& t, HWND& h, HWND& l, int lo, int hi, int at) {
            d->add(label(t), row, 0, lw, line_h(), W_);
            h = make(TRACKBAR_CLASSW, "", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS);
            SendMessageW(h, TBM_SETRANGE, FALSE, MAKELPARAM(lo, hi));
            SendMessageW(h, TBM_SETPAGESIZE, 0, 5);
            SendMessageW(h, TBM_SETPOS, TRUE, at);
            d->add(h, row, 1, S(260), edit_h(), EW);
            l = label("", f_bold, SS_CENTERIMAGE);
            d->add(l, row, 2, text_w("48 WPM", f_bold) + S(10), edit_h(), W_);
        };
        slide(0, "Letter speed", speed_, speed_lbl_, 6, FASTEST, number("cwkey_wpm", 18, 6, FASTEST));
        slide(1, "Overall speed", over_, over_lbl_, SLOWEST, FASTEST, number("cwkey_overall", 10, SLOWEST, FASTEST));
        d->add(label("Spacing"), 2, 0, lw, line_h(), W_);
        Grid* sp = d->add_grid(2, 1, EW, 2);
        sp->hgap = S(8);
        sp->col_weight(1, 1);
        spacing_ = combo({"Standard", "Farnsworth"}, false, u::get(app_->settings, "cwkey_spacing") == "farnsworth" ? "Farnsworth" : "Standard", [this]() { speeds(true); });
        sp->add(spacing_, 0, 0, edit_w(14), edit_h(), W_);
        gaps_ = label("", f_small, SS_CENTERIMAGE);
        sp->add(gaps_, 0, 1, S(330), edit_h(), EW);

        Grid* ear = root.add_grid(1, 0, EW);
        ear->hgap = S(8);
        ear->col_weight(1, 1);
        practice_ = check("Practice: only on this computer", false, [this]() { say(checked(practice_) ? "Practice: nothing is transmitted." : "Messages and typed text go over the radio."); });
        ear->add(practice_, 0, 0, text_w("Practice: only on this computer") + S(26), edit_h(), W_);
        ear_ = combo({}, false, "", [this]() { if (auto o = output()) { save("voicekey_listen", o->id); save("voicekey_listen_name", o->name); } });
        ear->add(ear_, 0, 1, S(180), edit_h(), EW);
        StrVec tones;
        for (int hz = 400; hz <= 900; hz += 50) tones.push_back(std::to_string(hz) + " Hz");
        tone_ = combo(tones, false, std::to_string(number("cwkey_tone", 600, 400, 900) / 50 * 50) + " Hz", [this]() { save("cwkey_tone", std::to_string(hz())); });
        ear->add(tone_, 0, 2, edit_w(9), edit_h(), W_);
        ear->add(label("Volume"), 0, 3, text_w("Volume"), line_h(), W_);
        vol_ = make(TRACKBAR_CLASSW, "", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS);
        SendMessageW(vol_, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
        SendMessageW(vol_, TBM_SETPOS, TRUE, number("cwkey_volume", 40, 0, 100));
        ear->add(vol_, 0, 4, S(110), edit_h(), W_);

        Grid* o = root.add_grid(2, 0, EW);
        o->hgap = S(8);
        o->col_weight(3, 1);
        repeat_ = check("Repeat (F12)", false, [this]() { pause_now(); });   // off each time: a CQ begins to repeat only when it is wanted
        o->add(repeat_, 0, 0, text_w("Repeat (F12)") + S(26), edit_h(), W_);
        o->add(label("Pause"), 0, 1, text_w("Pause"), line_h(), W_);
        Str p = u::get(app_->settings, "cwkey_pause");
        pause_ = combo({"3 seconds", "5 seconds", "10 seconds"}, false, (p == "3" || p == "10" ? p : Str("5")) + " seconds", [this]() { save("cwkey_pause", std::to_string(pause())); pause_now(); });
        o->add(pause_, 0, 2, edit_w(12), edit_h(), W_);
        const Str hint = "F1 to F10: send    Ctrl+F1 to F10: listen here";
        o->add(label(hint, f_small), 0, 3, text_w(hint, f_small) + S(6), line_h(), E_);

        Grid* g = root.add_grid(3, 0, NSEW);
        g->hgap = S(8);
        g->vgap = S(4);
        g->col_weight(1, 1);
        for (int i = 1; i <= MESSAGES; i++) {
            g->add(button(u::fmt("Send %d (F%d)", i, i), [this, i]() { play(i, false); }), i - 1, 0, button_w("Send 10 (F10)") + S(6), button_h(), W_);
            const Str k = u::fmt("cwkey_text_%d", i);
            text_[i] = edit(app_->settings.count(k) ? app_->settings[k] : Str(EXAMPLES[i - 1]), ES_UPPERCASE);
            SendMessageW(text_[i], EM_SETLIMITTEXT, 300, 0);
            on_command(text_[i], [this, i](int code) { if (code == EN_KILLFOCUS) keep(i); if (code == EN_SETFOCUS) into_ = i; });
            g->add(text_[i], i - 1, 1, S(300), edit_h(), EW);
            g->add(button("Listen", [this, i]() { play(i, true); }), i - 1, 2, button_w("Listen"), button_h(), W_);
        }
        Grid* y = root.add_grid(4, 0, EW);
        y->hgap = S(8);
        y->col_weight(1, 1);
        y->add(label("Type and send"), 0, 0, text_w("Type and send") + S(4), line_h(), W_);
        type_ = edit("", ES_UPPERCASE);
        SendMessageW(type_, EM_SETLIMITTEXT, 1000, 0);
        SendMessageW(type_, EM_SETCUEBANNER, TRUE, (LPARAM)L"what you type here is sent at once");
        on_command(type_, [this](int code) { if (code == EN_CHANGE) typing(); });
        y->add(type_, 0, 1, S(400), edit_h(), EW);

        Grid* b = root.add_grid(5, 0, EW);
        b->hgap = S(8);
        b->col_weight(0, 1);
        state_.create(this);
        state_.paint = [this](Graphics& gr, int w, int h) { draw(gr, w, h); };
        b->add(state_.hwnd, 0, 0, S(400), S(46), EW);
        stop_ = button("Stop (Esc)", [this]() { stop_now(); }, true);
        b->add(stop_, 0, 1, button_w("Stop (Esc)") + S(20), S(46), W_);

        HMENU bar = CreateMenu(), m = CreatePopupMenu(), in = CreatePopupMenu();
        for (int i = 0; i < (int)(sizeof WORDS / sizeof *WORDS); i++) {
            if (i == 8) AppendMenuW(in, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(in, MF_STRING, 400 + i, u::W(Str(WORDS[i].name) + "\t" + WORDS[i].what).c_str());
            on_menu(400 + i, [this, i]() {
                HWND h = into_ ? text_[into_] : text_[1];
                SetFocus(h);
                SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)u::W(WORDS[i].name).c_str());
            });
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)in, L"Insert into the message");
        AppendMenuW(m, MF_STRING, 420, L"Fill empty messages with the examples");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 421, L"CW Decoder");
        AppendMenuW(m, MF_STRING, 422, L"Look for sound devices again");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 423, L"Close");
        on_menu(420, [this]() { for (int i = 1; i <= MESSAGES; i++) if (u::trim(text(text_[i])).empty()) { set_text(text_[i], EXAMPLES[i - 1]); keep(i); } });
        on_menu(421, [this]() { open_cw_decoder(app_); });
        on_menu(422, [this]() { fill(); say("The list of sound devices is up to date."); });
        on_menu(423, [this]() { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"Messages");
        SetMenu(hwnd, bar);

        fill();
        speeds(false);
        say("Put the radio in CW, then press Send or F1 to F10.");
        on_close = [this]() { finish(); return true; };
        on_destroy = [this]() { finish(); if (g_win == this) { g_win = nullptr; keyer_closed(app_, this); } };
        destroy_later();
        show();
        set_timer(40, [this]() { tick(); });
        tick();
    }
    void press(int i) override { if (busy() && job_->message == i && !job_->stop) stop_now(); else play(i, false); }
    void press_listen(int i) override { if (busy() && job_->message == i && !job_->radio && !job_->stop) stop_now(); else play(i, true); }
    void toggle_repeat() override {
        set_check(repeat_, !checked(repeat_));
        pause_now();
        if (!busy()) say(checked(repeat_) ? "Repeat is on." : "Repeat is off.");
    }
    void typed() override { if (busy() && job_->message && job_->pause) job_->last = true; }
    void stop_now() override {
        next_ = nullptr;
        if (busy()) { job_->stop = true; forget(); }
        else say("Nothing is being sent.");
    }
    bool sending() const override { return busy() && job_->radio; }
    void receive() override { if (!sending()) return; next_ = nullptr; halt(5); }
    void leave() override { finish(); if (hwnd) DestroyWindow(hwnd); }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && (m.hwnd == hwnd || IsChild(hwnd, m.hwnd))) {
            for (HWND c : {spacing_, ear_, tone_, pause_}) if (SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0)) return false;
            stop_now();
            return true;
        }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_HSCROLL && speed_ && over_ && gaps_ && ((HWND)lp == speed_ || (HWND)lp == over_)) { moved_ = (HWND)lp; speeds(LOWORD(wp) != TB_THUMBTRACK); return 0; }
        if (msg == WM_HSCROLL && vol_ && (HWND)lp == vol_) { if (LOWORD(wp) != TB_THUMBTRACK) save("cwkey_volume", std::to_string(SendMessageW(vol_, TBM_GETPOS, 0, 0))); return 0; }
        return Window::handle(msg, wp, lp);
    }

private:
    App* app_;
    HWND speed_ = nullptr, speed_lbl_ = nullptr, over_ = nullptr, over_lbl_ = nullptr, spacing_ = nullptr, gaps_ = nullptr, practice_ = nullptr, ear_ = nullptr, tone_ = nullptr, vol_ = nullptr;
    HWND repeat_ = nullptr, pause_ = nullptr, type_ = nullptr, stop_ = nullptr, moved_ = nullptr;
    HWND text_[MESSAGES + 1]{};
    PaintBox state_;
    std::vector<snd::Device> out_;
    std::shared_ptr<Job> job_;
    std::function<void()> next_;
    Str line_;
    bool wrong_ = false, was_busy_ = true, own_ = false;
    int into_ = 0;

    int number(const char* k, int def, int lo, int hi) const { return (int)std::clamp<long long>(u::to_int(u::get(app_->settings, k)).value_or(def), lo, hi); }
    void save(const Str& k, const Str& v) {
        if (app_->settings.count(k) && app_->settings[k] == v) return;
        app_->settings[k] = v;
        app_->log->set_settings({{k, v}});
    }
    void keep(int i) { const Str k = u::fmt("cwkey_text_%d", i), v = u::trim(text(text_[i])); if (app_->settings.count(k) || v != EXAMPLES[i - 1]) save(k, v); }
    int pause() const { int i = (int)SendMessageW(pause_, CB_GETCURSEL, 0, 0); return i == 0 ? 3 : i == 2 ? 10 : 5; }
    void pause_now() { if (busy() && job_->message) job_->pause = checked(repeat_) ? pause() : 0; }
    int hz() const { return 400 + 50 * std::max(0, (int)SendMessageW(tone_, CB_GETCURSEL, 0, 0)); }
    int wpm() const { return (int)SendMessageW(speed_, TBM_GETPOS, 0, 0); }
    bool farnsworth() const { return SendMessageW(spacing_, CB_GETCURSEL, 0, 0) == 1; }
    double overall() const { return farnsworth() ? (double)SendMessageW(over_, TBM_GETPOS, 0, 0) : 0; }
    void speeds(bool keep) {
        const int w = wpm();
        int all = (int)SendMessageW(over_, TBM_GETPOS, 0, 0);
        if (farnsworth() && all > w) { if (moved_ == over_) SendMessageW(speed_, TBM_SETPOS, TRUE, all); else SendMessageW(over_, TBM_SETPOS, TRUE, all = w); }
        set_text(speed_lbl_, u::fmt("%d WPM", wpm()));
        ui::enable(over_, farnsworth());
        set_text(over_lbl_, farnsworth() ? u::fmt("%d WPM", all) : "");
        const cw::Timing t = cw::timing(wpm(), overall());
        set_text(gaps_, u::fmt("%.2f s between letters, %.2f s between words%s", t.letter, t.word, farnsworth() ? "" : " (3 and 7 dots)"));
        if (!keep) return;
        save("cwkey_wpm", std::to_string(wpm()));
        save("cwkey_overall", std::to_string((int)SendMessageW(over_, TBM_GETPOS, 0, 0)));
        save("cwkey_spacing", farnsworth() ? "farnsworth" : "standard");
    }
    void fill() {
        out_ = snd::devices(false);
        const Str id = u::get(app_->settings, "voicekey_listen"), name = u::get(app_->settings, "voicekey_listen_name");
        int at = -1;
        SendMessageW(ear_, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < out_.size(); i++) {
            SendMessageW(ear_, CB_ADDSTRING, 0, (LPARAM)u::W(out_[i].name).c_str());
            if (!id.empty() && out_[i].id == id) at = (int)i;
        }
        for (size_t i = 0; i < out_.size() && at < 0; i++) if (!name.empty() && out_[i].name == name) at = (int)i;
        for (size_t i = 0; i < out_.size() && at < 0; i++) if (!snd::radio_like(out_[i].name) && u::contains(u::lower(out_[i].name), "speaker")) at = (int)i;
        SendMessageW(ear_, CB_SETCURSEL, at, 0);
    }
    std::optional<snd::Device> output() const {
        int i = (int)SendMessageW(ear_, CB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)out_.size()) return std::nullopt;
        return out_[i];
    }
    void say(const Str& s, bool wrong = false) { line_ = s; wrong_ = wrong; state_.redraw(); }
    bool busy() const { return job_ && !job_->done; }
    void halt(double secs) {
        if (!job_) return;
        job_->stop = true;
        double t = u::mono_seconds();
        while (!job_->done && u::mono_seconds() - t < secs) Sleep(10);
    }
    void finish() {
        for (int i = 1; i <= MESSAGES && IsWindow(text_[1]); i++) keep(i);
        next_ = nullptr;
        halt(8);
    }
    static Str first_word(const Str& s) { auto v = u::split_ws(s); return v.empty() ? Str() : v[0]; }
    // the fill-in words and signs of a message. false: something is missing, and it was said
    bool complete(int i, bool listen, Str& out) {
        Str s = u::upper(u::trim(text(text_[i])));
        if (s.empty()) { say(u::fmt("Message %d is empty: type it first.", i), true); return false; }
        const std::vector<std::pair<Str, Str>> vals = {
            {"{MYCALL}", u::get(app_->settings, "station_callsign")}, {"{CALL}", app_->form("call")}, {"{RST}", app_->form("rst_sent")}, {"{NAME}", first_word(app_->form("name"))},
            {"{NR}", app_->form("stx_string")}, {"{MYNAME}", first_word(u::get(app_->settings, "my_name"))}, {"{GRID}", u::get(app_->settings, "my_gridsquare")}, {"{PARK}", app_->form("my_pota_ref")}};
        for (size_t k = 0; k < vals.size(); k++) {
            if (!u::contains(s, vals[k].first)) continue;
            const Str v = u::upper(u::trim(vals[k].second));
            if (v.empty() && !listen) { say(u::fmt("Not sent: message %d needs ", i) + WORDS[k].what + ", and that is empty.", true); return false; }
            s = u::replace_all(s, vals[k].first, v);
        }
        for (auto& [a, b] : std::vector<std::pair<Str, Str>>{{"<AR>", "+"}, {"<BT>", "="}, {"<KN>", "("}, {"<SK>", "*"}}) s = u::replace_all(s, a, b);
        for (char c : s) if (!cw::known(c)) {
            say(c == '{' || c == '<' ? u::fmt("Message %d has a fill-in word that is not known. See Messages > Insert into the message.", i)
                                     : u::fmt("Message %d has a character that Morse code does not have: ", i) + ((unsigned char)c < 128 ? Str(1, c) : Str("a letter with an accent")), true);
            return false;
        }
        out = u::trim(s);
        return !out.empty();
    }
    bool way(bool listen, Way& w, bool& radio) {
        radio = !listen && !checked(practice_);
        w.wpm = wpm();
        w.overall = overall();
        w.hz = hz();
        w.volume = SendMessageW(vol_, TBM_GETPOS, 0, 0) / 125.0;
        if (!radio) {
            auto o = output();
            if (!o) { say("Choose the sound output to listen on first.", true); return false; }
            w.out = *o;
            return true;
        }
        if (app_->rig_left_alone()) { say("An external program has the radio. Turn off Tools > External Logging first.", true); return false; }
        if (rig_panel_busy()) { say("Rig Control is transmitting, or saving or loading settings. Wait until it is done.", true); return false; }
        Str kind, model;
        int power = 0;
        if (!rig_chosen(app_, kind, model, power)) { say("No radio is set up. Tick Practice to hear the code on this computer.", true); return false; }
        w.cmds = std::make_shared<RigCommands>(model, kind, power);
        if (!w.cmds->has_cw) { say("The computer cannot make this radio send CW. Tick Practice to hear the code on this computer.", true); return false; }
        if (!app_->rig_now()) { say("The radio is not connected, so nothing was sent.", true); return false; }
        w.get = [a = app_]() { return a->rig_now(); };
        return true;
    }
    void begin(const std::shared_ptr<Job>& j, const Way& w) {
        job_ = j;
        std::thread([j, w]() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);   // it mostly sleeps, but must wake in time
            timeBeginPeriod(1);
            if (j->message) send_message(j, w); else send_typed(j, w);
            timeEndPeriod(1);
            j->act = IDLE;
            j->done = true;
        }).detach();
        tick();
    }
    void play(int i, bool listen) {
        if (busy()) { job_->stop = true; forget(); next_ = [this, i, listen]() { play(i, listen); }; return; }
        auto j = std::make_shared<Job>();
        Way w;
        if (!complete(i, listen, j->text) || !way(listen, w, j->radio)) return;
        j->message = i;
        j->pause = checked(repeat_) && !listen ? pause() : 0;
        begin(j, w);
    }
    // ---- typed text: the box holds what is not sent yet, so Backspace takes back only that
    void forget() { own_ = true; set_text(type_, ""); own_ = false; if (job_) { std::lock_guard<std::mutex> g(job_->mx); job_->queue.clear(); job_->popped = 0; } }
    void take_sent() {   // letters that went out leave the box
        int n;
        { std::lock_guard<std::mutex> g(job_->mx); n = job_->popped; job_->popped = 0; }
        if (!n) return;
        DWORD a = 0, b = 0;
        SendMessageW(type_, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
        own_ = true;
        SendMessageW(type_, EM_SETSEL, 0, n);
        SendMessageW(type_, EM_REPLACESEL, FALSE, (LPARAM)L"");
        SendMessageW(type_, EM_SETSEL, a > (DWORD)n ? a - n : 0, b > (DWORD)n ? b - n : 0);
        own_ = false;
    }
    static Str plain(const Str& t) { Str o; for (char c : u::upper(t)) o += cw::known(c) ? c : ' '; return o; }   // one for one, so the places agree
    void typing() {
        if (own_) return;
        if (busy() && job_->message) { job_->stop = true; next_ = [this]() { typing(); }; return; }
        if (busy()) {
            take_sent();
            const Str t = plain(text(type_));
            std::lock_guard<std::mutex> g(job_->mx);
            // letters may have gone out between the two: they are the first ones of the box
            job_->queue = (int)t.size() > job_->popped ? t.substr(job_->popped) : Str();
            return;
        }
        const Str t = plain(text(type_));
        if (u::trim(t).empty()) return;
        auto j = std::make_shared<Job>();
        Way w;
        if (!way(false, w, j->radio)) { forget(); return; }
        j->queue = t;
        begin(j, w);
    }
    void tick() {
        if (job_ && !job_->message) take_sent();
        bool b = busy();
        if (b) state_.redraw();
        if (job_ && job_->done) {
            auto j = job_;
            job_ = nullptr;
            { std::lock_guard<std::mutex> g(j->mx); say(j->result, j->bad); }
            b = false;
            if (!j->message) { if (j->bad || j->stop) forget(); else if (!u::trim(text(type_)).empty() && !next_) next_ = [this]() { typing(); }; }   // typed in the last moment
        }
        if (b != was_busy_) {
            was_busy_ = b;
            for (HWND h : {speed_, spacing_, practice_, ear_, tone_}) ui::enable(h, !b);
            ui::enable(over_, !b && farnsworth());
            ui::enable(stop_, b);
            state_.redraw();
        }
        if (!b && next_) { auto f = next_; next_ = nullptr; f(); }
    }
    void draw(Graphics& g, int w, int h) {
        const int act = busy() ? job_->act.load() : IDLE;
        const bool radio = act != IDLE && job_->radio;
        g.Clear(act == IDLE ? Color(255, 0x30, 0x38, 0x40) : act == PAUSE ? Color(255, 0x1c, 0x5a, 0x34) : radio ? Color(255, 0xa0, 0x18, 0x18) : Color(255, 0x1c, 0x44, 0x70));
        StringFormat sf(StringFormat::GenericTypographic());
        sf.SetLineAlignment(StringAlignmentCenter);
        sf.SetFormatFlags(sf.GetFormatFlags() | StringFormatFlagsMeasureTrailingSpaces | StringFormatFlagsNoWrap);
        SolidBrush white(Color(255, 255, 255, 255)), dim(Color(255, 0xd8, 0xb0, 0xb0)), warn(Color(255, 0xff, 0xc0, 0x90)), bar(Color(255, 0xff, 0xe0, 0x80));
        if (act == IDLE || act == PAUSE) {
            Font f(L"Segoe UI", (REAL)S(13), FontStyleRegular, UnitPixel);
            StringFormat wrap;
            wrap.SetLineAlignment(StringAlignmentCenter);
            const Str t = act == PAUSE ? u::fmt("Listening. Message %d again in %d s", job_->message, std::max(1, (int)std::ceil(job_->len - job_->at))) : line_;
            g.DrawString(u::W(t).c_str(), -1, &f, RectF((REAL)S(8), 0, (REAL)w - S(14), (REAL)h), &wrap, wrong_ && act == IDLE ? &warn : &white);
            return;
        }
        Font small(L"Segoe UI", (REAL)S(11), FontStyleBold, UnitPixel), big(L"Consolas", (REAL)S(17), FontStyleBold, UnitPixel);
        const Str head = Str(radio ? "ON THE AIR" : "Practice, on this computer") + (job_->message ? u::fmt(": message %d", job_->message) : Str(": typed text")) +
                         (job_->message && job_->pause ? u::fmt("   (%d)", job_->count.load()) : "");
        g.DrawString(u::W(head).c_str(), -1, &small, RectF((REAL)S(8), (REAL)S(2), (REAL)w - S(14), (REAL)S(16)), &sf, &white);
        Str sent, rest;
        if (job_->message) {   // the letters sent, without counting spaces
            int n = job_->shown;
            size_t i = 0;
            for (; i < job_->text.size() && n > 0; i++) if (job_->text[i] != ' ') n--;
            sent = job_->text.substr(0, i);
            rest = job_->text.substr(i);
        } else { std::lock_guard<std::mutex> l(job_->mx); sent = job_->sent; rest = job_->queue; }
        const int fit = std::max(10, (w - S(16)) / std::max(1, S(10)));
        if ((int)sent.size() > fit * 2 / 3) sent = sent.substr(sent.size() - fit * 2 / 3);
        sent = u::replace_all(sent, "*", "\xE2\x9C\x93");
        rest = u::replace_all(rest, "*", "\xE2\x9C\x93");
        RectF box;
        const std::wstring a = u::W(sent), b = u::W(rest);
        g.MeasureString(a.c_str(), -1, &big, PointF(0, 0), &sf, &box);
        const REAL x = (REAL)S(8), y = (REAL)S(16), hh = (REAL)h - S(20);
        g.DrawString(a.c_str(), -1, &big, RectF(x, y, (REAL)w, hh), &sf, &white);
        g.DrawString(b.c_str(), -1, &big, RectF(x + (a.empty() ? 0 : box.Width), y, (REAL)w * 3, hh), &sf, &dim);
        if (job_->message && job_->len > 0) g.FillRectangle(&bar, RectF(0, (REAL)h - S(4), (REAL)(w * std::min(1.0, job_->at / job_->len)), (REAL)S(4)));
    }
};
}  // namespace

void open_cw_keyer(App* app) {
    if (g_win) { ShowWindow(g_win->hwnd, SW_RESTORE); SetForegroundWindow(g_win->hwnd); return; }
    if (keyer) keyer->leave();
    keyer_opens(app, new CwKeyer(app));
}
