// Voice Key: ten messages recorded from a microphone of this computer and played over the radio through its sound input.
// One thread does one thing at a time (record, listen, transmit); the window shows what it does. The recordings are ordinary
// WAV files in the data folder.
#include "app.h"
#include "paintbox.h"
#include "rigctl.h"
#include "sound.h"
#include "fkeys.h"
#include <endpointvolume.h>
#include <array>
#include <future>

using namespace ui;
using namespace Gdiplus;
using namespace snd;

namespace {
const int MESSAGES = 10, LONGEST = 120 * RATE;
double repeat_limit() {   // seconds; a test may ask for less, never for more
    const char* e = getenv("HAMLOG_VOICE_LIMIT_SECONDS");
    double v = e ? atof(e) : 0;
    return v > 0 && v < 600 ? v : 600;
}
// The silence at the two ends of a recording, in samples. The room's own noise counts as silence, and so does the click of the mouse button.
struct Silence { size_t head = 0, tail = 0; };
Silence silence(const Samples& s, int rate) {
    const size_t step = rate / 50, n = s.size() / step;       // 20 ms
    if (n < 25) return {};
    std::vector<int> peak(n);
    for (size_t i = 0; i < n; i++) peak[i] = loudest(&s[i * step], step);
    std::vector<int> sorted = peak;
    std::sort(sorted.begin(), sorted.end());
    const int top = sorted[n - 1 - n / 50], noise = sorted[n / 20];
    if (top < 300) return {};
    const double limit = std::min(std::max(top * 0.04, noise * 2.0), top * 0.25);
    auto sound = [&](size_t i) { return i + 3 <= n && peak[i] > limit && peak[i + 1] > limit && peak[i + 2] > limit; };   // 60 ms on end
    size_t a = 0, b = n;
    while (a < n && !sound(a)) a++;
    if (a == n) return {};
    while (b > a + 3 && !sound(b - 3)) b--;
    a = a > 10 ? a - 10 : 0;                                  // 0.2 s stay before, for a soft first letter, 0.3 s after
    b = std::min(n, b + 15);
    Silence q{a * step, b == n ? 0 : s.size() - b * step};
    if (q.head < (size_t)rate / 10) q.head = 0;               // less than 0.1 s is not worth a question
    if (q.tail < (size_t)rate / 10) q.tail = 0;
    return q;
}
void strip_beginning(Samples& s, const Silence& q) { s.erase(s.begin(), s.begin() + q.head); }
void strip_end(Samples& s, const Silence& q) { s.resize(s.size() - q.tail); }
Str seconds(size_t samples, int rate) { return u::fmt("%.1f s", (double)samples / rate); }
bool wav_write(const Str& path, const Samples& s, int rate) {   // the old file stays until the new one is whole
    if (u::write_file(path + ".new", wav_bytes(s, rate)) && MoveFileExW(u::W(path + ".new").c_str(), u::W(path).c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    u::remove_file(path + ".new");
    return false;
}
class SilenceDialog : public Window {   // after a recording: what to take off
public:
    bool head = false, tail = false;
    SilenceDialog(Window* owner, int message, const Silence& q, int rate) {
        create("Remove silence", 380, 170, owner, false, true);
        root.margin = S(14);
        root.vgap = S(8);
        root.add(label(u::fmt("Message %d has silence in it. Remove it?", message)), 0, 0, S(340), line_h(), W_);
        const Str a = "At the beginning: " + seconds(q.head, rate), b = "At the end: " + seconds(q.tail, rate);
        if (q.head) { head_ = check(a, true); root.add(head_, 1, 0, text_w(a) + S(30), edit_h(), W_); }
        if (q.tail) { tail_ = check(b, true); root.add(tail_, 2, 0, text_w(b) + S(30), edit_h(), W_); }
        Grid* g = root.add_grid(3, 0, E_);
        g->hgap = S(8);
        g->add(button("Remove", [this]() { head = head_ && checked(head_); tail = tail_ && checked(tail_); close(1); }, true), 0, 0, button_w("Remove") + S(16), button_h(), W_);
        g->add(button("Keep all", [this]() { close(0); }), 0, 1, button_w("Keep all") + S(16), button_h(), W_);
        SIZE need = root.measure();
        RECT r{0, 0, std::max<LONG>(need.cx, S(360)), need.cy};
        AdjustWindowRectEx(&r, GetWindowLongW(hwnd, GWL_STYLE), FALSE, GetWindowLongW(hwnd, GWL_EXSTYLE));
        SetWindowPos(hwnd, nullptr, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
        center_on(owner);
    }
private:
    HWND head_ = nullptr, tail_ = nullptr;
};
// All messages play equally loud, whatever they were recorded at. The file stays as it is.
void even_out(Samples& s, int rate) {
    const size_t step = rate / 20, n = s.size() / step;       // 50 ms
    const int top = loudest(s.data(), s.size());
    if (!n || top < 300) return;                              // silence stays silence
    std::vector<double> power(n);
    double most = 0;
    for (size_t i = 0; i < n; i++) {
        for (size_t k = i * step; k < (i + 1) * step; k++) power[i] += (double)s[k] * s[k];
        most = std::max(most, power[i] /= step);
    }
    double sum = 0;
    size_t used = 0;
    for (double p : power) if (p > most / 100) { sum += p; used++; }   // the gaps between words do not count
    if (!used || sum <= 0) return;
    const double gain = std::min({2600 / std::sqrt(sum / used), 29000.0 / top, 10.0});   // -22 dB, a well recorded voice
    for (auto& x : s) x = (int16_t)std::lround(x * gain);
}

// ---------------------------------------------------------------- the equalizer
const int BANDS = 7, MOST = 12;                                // dB up or down
const int BAND_HZ[BANDS] = {100, 200, 400, 800, 1500, 2200, 3000};   // what a radio sends of a voice
const double BAND_Q[BANDS] = {1.4, 1.4, 1.4, 1.4, 1.9, 2.7, 2.9};    // the upper ones are closer together
typedef std::array<int, BANDS> Curve;                          // dB for each band
std::atomic<int> g_curve[BANDS];                               // as the dials stand; all 0 when it is off
Curve curve_now() { Curve c; for (int i = 0; i < BANDS; i++) c[i] = g_curve[i]; return c; }
class Equalizer {   // one filter for each band, one after the other. Keeps its state, so the sound may come in pieces
public:
    explicit Equalizer(int rate) : rate_(rate) { c_.fill(0); }
    void set(const Curve& c) {
        for (int i = 0; i < BANDS; i++) {
            if (c[i] == c_[i]) continue;
            const double a = std::pow(10, c[i] / 40.0), w = 2 * 3.14159265358979 * BAND_HZ[i] / rate_, al = std::sin(w) / (2 * BAND_Q[i]), n = 1 + al / a;
            auto& f = f_[i];
            f.b0 = (1 + al * a) / n; f.b1 = -2 * std::cos(w) / n; f.b2 = (1 - al * a) / n; f.a2 = (1 - al / a) / n;   // a1 is b1
            if (!c_[i]) f.x1 = f.x2 = f.y1 = f.y2 = 0;
        }
        c_ = c;
    }
    void run(std::vector<double>& s) {
        for (int i = 0; i < BANDS; i++) {
            if (!c_[i]) continue;
            auto f = f_[i];
            for (auto& x : s) {
                const double y = f.b0 * x + f.b1 * f.x1 + f.b2 * f.x2 - f.b1 * f.y1 - f.a2 * f.y2;
                f.x2 = f.x1; f.x1 = x; f.y2 = f.y1; f.y1 = y;
                x = y;
            }
            f_[i] = f;
        }
    }
private:
    struct Band { double b0 = 1, b1 = 0, b2 = 0, a2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
    int rate_;
    Curve c_;
    Band f_[BANDS];
};
// ---------------------------------------------------------------- the compressor
// Soft words become louder and the loudest are held back, so more of the voice comes through noise. The peaks stay as high as
// they were without it, so the radio is not driven harder. 3 to 1 with a quick grip and a slow release, then a limiter that
// looks 5 ms ahead and therefore never clips. What is much softer than a voice, such as the noise of the room, is not raised.
const int SQUEEZE_MOST = 15;                                   // dB
std::atomic<int> g_squeeze{0};                                 // as the dial stands
class Compressor {   // for a voice that even_out() or Even has made 2600 loud. Keeps its state, so the sound may come in pieces
public:
    explicit Compressor(int rate) : rate_(rate), step_(std::max(1, rate / 1000)), ahead_(std::max(2, rate / 200)), late_(ahead_, 0.0), part_(ahead_, 1.0), sum_(ahead_) {}
    int delay() const { return ahead_ - 1; }                   // samples by which the sound comes out later
    void set(int db) { db_ = db; }
    void run(std::vector<double>& s, double ceiling = 0) {     // ceiling 0: the peaks this voice had lately
        for (auto& x : s) {
            power_ += x * x;
            if (++n_ == step_) { next(std::sqrt(power_ / step_)); n_ = 0; power_ = 0; }
            peak_ = std::max(std::fabs(x), smooth_ > 1e6 ? peak_ * fade_ : peak_);   // not forgotten in a pause
            const double top = ceiling > 0 ? ceiling : peak_;
            gain_ += slope_;
            const double y = x * gain_, need = std::fabs(y) > top ? top / std::fabs(y) : 1;
            while (!low_.empty() && low_.back().second >= need) low_.pop_back();   // the smallest of the last 5 ms
            low_.push_back({at_, need});
            if (low_.front().first <= at_ - ahead_) low_.pop_front();
            const double low = low_.front().second;
            held_ = low < held_ ? low : held_ + (low - held_) * back_;
            const size_t i = (size_t)(at_ % ahead_);
            sum_ += held_ - part_[i];
            part_[i] = held_;
            late_[i] = y;
            at_++;
            x = late_[(size_t)(at_ % ahead_)] * std::min(1.0, sum_ / ahead_);
        }
    }
private:
    static double toward(double from, double to, double ms) { return from + (to - from) * (1 - std::exp(-1 / ms)); }   // one step is 1 ms
    void next(double level) {
        smooth_ = toward(smooth_, level * level, 5);
        const double db = 10 * std::log10(smooth_ + 1) - 73;   // 73: a loud syllable, 4500
        const double over = std::max(0.0, db + 1.5 * db_) * 2 / 3;               // 3 to 1: db_ less at a loud syllable
        const double lift = db_ * 4 / 3.0;                                       // up to a third of it goes into the limiter
        const double hush = std::clamp(2 * (-27 - db), 0.0, lift);               // softer than 200: less and less of it
        less_ = toward(less_, over, over > less_ ? 10 : 250);
        hush_ = toward(hush_, hush, hush < hush_ ? 20 : 300);
        lift_ = toward(lift_, lift, 20);
        slope_ = (std::pow(10, (lift_ - less_ - std::min(hush_, lift_)) / 20) - gain_) / step_;
    }
    int rate_, step_, ahead_, db_ = 0, n_ = 0;
    double power_ = 0, smooth_ = 0, less_ = 0, hush_ = 0, lift_ = 0, gain_ = 1, slope_ = 0;
    double peak_ = 8000, fade_ = std::exp(-1.0 / (3.0 * rate_)), held_ = 1, back_ = 1 - std::exp(-1.0 / (0.06 * rate_));
    long long at_ = 0;
    std::deque<std::pair<long long, double>> low_;
    std::vector<double> late_, part_;
    double sum_;
};
struct Tone {   // what the equalizer and the dial are set to
    Curve curve{};
    int squeeze = 0;
    bool operator!=(const Tone& o) const { return curve != o.curve || squeeze != o.squeeze; }
};
Tone tone_now() { return {curve_now(), g_squeeze}; }
// A message as it is heard: through the equalizer and the compressor, and as loud as the others whatever the dials do.
Samples shaped(const Samples& raw, int rate, const Tone& t, double volume = 1) {
    const Curve& c = t.curve;
    Samples s = raw;
    if (c != Curve{}) {
        std::vector<double> d(raw.begin(), raw.end());
        Equalizer eq(rate);
        eq.set(c);
        eq.run(d);
        double top = 1;
        for (double x : d) top = std::max(top, std::fabs(x));
        const double fit = std::min(1.0, 32000 / top);         // never clipped
        for (size_t i = 0; i < s.size(); i++) s[i] = (int16_t)std::lround(d[i] * fit);
    }
    even_out(s, rate);
    if (t.squeeze && !s.empty()) {
        Compressor press(rate);
        press.set(t.squeeze);
        std::vector<double> d(s.begin(), s.end());
        d.resize(s.size() + press.delay());
        press.run(d, std::max(1, loudest(s.data(), s.size())));
        for (size_t i = 0; i < s.size(); i++) s[i] = (int16_t)std::lround(d[i + press.delay()]);
    }
    if (volume != 1) for (auto& x : s) x = (int16_t)std::lround(x * volume);
    return s;
}

class MicLevel {   // the level of a microphone in Windows, the one in its sound settings
public:
    ~MicLevel() { close(); }
    void open(const Str& id) {
        if (id == id_) return;
        close();
        id_ = id;
        if (id.empty() || !test_dir().empty()) return;
        IMMDeviceEnumerator* e = nullptr;
        IMMDevice* d = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&e))) {
            if (SUCCEEDED(e->GetDevice(u::W(id).c_str(), &d))) { d->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, (void**)&v_); d->Release(); }
            e->Release();
        }
    }
    void close() { if (v_) v_->Release(); v_ = nullptr; id_.clear(); }
    int get(bool& muted) const {   // percent, -1: it has none
        muted = false;
        if (!test_dir().empty()) return id_.empty() ? -1 : (int)std::lround(test_level() * 100);
        float f = 0;
        BOOL m = FALSE;
        if (!v_ || FAILED(v_->GetMasterVolumeLevelScalar(&f))) return -1;
        muted = SUCCEEDED(v_->GetMute(&m)) && m;
        return (int)std::lround(f * 100);
    }
    void set(int percent) {
        if (!test_dir().empty()) { test_level() = percent / 100.0f; return; }
        if (!v_) return;
        v_->SetMasterVolumeLevelScalar(percent / 100.0f, nullptr);
        BOOL m = FALSE;
        if (percent && SUCCEEDED(v_->GetMute(&m)) && m) v_->SetMute(FALSE, nullptr);   // as the slider of Windows does
    }
private:
    Str id_;
    IAudioEndpointVolume* v_ = nullptr;
};

// Many microphones fall asleep after some seconds without use, and need 1 to 3 seconds to wake up: too long for F11. While
// the window is open the microphone is therefore kept opened. Nothing is recorded by that.
class Awake {
public:
    ~Awake() { hold(std::nullopt); }
    void hold(const std::optional<Device>& d) {
        if (!test_dir().empty()) return;
        const int turn = ++st_->turn;
        std::thread([st = st_, d, turn]() {                    // opening one that sleeps would hold up the window
            std::lock_guard<std::mutex> g(st->mx);
            if (turn != st->turn) return;                      // another one was chosen meanwhile
            if (st->h) waveInClose(st->h);
            st->h = nullptr;
            auto f = format(RATE);
            if (d && waveInOpen(&st->h, d->number, &f, 0, 0, CALLBACK_NULL)) st->h = nullptr;   // F11 or Record says what is wrong
        }).detach();
    }
private:
    struct State { std::mutex mx; std::atomic<int> turn{0}; HWAVEIN h = nullptr; };
    std::shared_ptr<State> st_ = std::make_shared<State>();
};

// ---------------------------------------------------------------- the thread
enum Act { IDLE, RECORD, LISTEN, SEND, PAUSE, LIVE, WAIT, STREAMS };   // LIVE: the microphone is on the air; WAIT: VOX waits for a voice; STREAMS: the radio's own VOX decides
enum How { MESSAGE, HOLD, VOX, STREAM };
struct Job {
    std::atomic<int> act{IDLE}, peak{0};
    std::atomic<int> pause{0};                                 // seconds between playbacks, 0: once. May change while it plays
    std::atomic<bool> stop{false}, last{false}, done{false};   // last: this playback ends, and no other follows
    std::atomic<double> at{0}, len{0};                         // seconds
    std::atomic<int> count{0};                                 // playbacks begun
    std::atomic<bool> recorded{false};                         // a new recording was written
    std::atomic<bool> release{false};                          // F11 was let go: what was said is still sent
    std::atomic<double> volume{1};
    int message = 0, how = MESSAGE;
    std::mutex mx;
    Str text;                                                  // how it ended, or what is wrong
    bool bad = false;
    void say(const Str& s, bool wrong = false) { std::lock_guard<std::mutex> g(mx); text = s; bad = wrong; }
};
struct Send {
    std::shared_ptr<RigCommands> cmds;                         // none: no radio is set up, it transmits by VOX
    std::function<std::shared_ptr<Rig>()> get;
    Samples raw;                                               // the message as it was recorded
    double volume = 1;
    int rate = RATE;
    Device out;
};
int level_at(const Samples& s, long long at, int rate) {       // the loudest of what plays now
    long long a = std::max(0LL, at - rate / 40), b = std::min((long long)s.size(), at + rate / 40);
    return a < b ? loudest(&s[a], (size_t)(b - a)) : 0;
}
std::atomic<double> g_data{0};                                 // until then a data mode of the radio is only ours

std::atomic<bool> g_digital{true};                             // Digital: USB and LSB go out in their data modes

// The radio on the air with the computer's sound, and surely back again.
class OnAir {
public:
    OnAir(const std::shared_ptr<Job>& j, const Send& s) : j_(j), s_(s), c_(s.cmds.get()) {}
    ~OnAir() { restore(); }
    void check() {   // throws a SoundError when it cannot be sent now
        if (!c_) return;
        auto r = s_.get();
        if (!r) throw SoundError("The radio is not connected.");
        if (rig_sends(*c_, *r)) throw SoundError("The radio is transmitting already.");
        std::tie(mode, filter_) = c_->get_mode(*r);
        if (!c_->voice_mode(mode)) throw SoundError("The radio is in " + mode + ". Choose SSB, AM or FM first.");
        mhz = rig_mhz(*c_, *r);
        check_input(*r);
    }
    void check_input(Rig& r) {
        digital_ = g_digital;
        const bool data = switches() || u::ends(mode, "-D");
        const Str in = c_->sound_input(r, data);
        const bool usb = u::contains(in, "USB") || u::contains(in, "M/U") || u::contains(in, "MUA");
        if (in == "MIC" || in == "LAN" || in == "WLAN" || (!in.empty() && !usb && radio_like(s_.out.name)))
            throw SoundError("Not sent: the radio takes its sound from " + in + ". In Rig Control > Settings, set \"" + c_->sound_item(data) + "\" to USB" + (c_->needs_data(mode) && !data ? ", or tick Digital." : "."));
    }
    bool switches() const { return c_->needs_data(mode) && (digital_ || (mode != "USB" && mode != "LSB")); }   // a data mode only for the message
    bool key() {     // false: stopped meanwhile
        if (!c_) return !j_->stop;
        auto r = s_.get();
        if (!r) throw SoundError("The radio is not connected.");
        if (digital_ != g_digital) check_input(*r);            // ticked or unticked between two playbacks
        if (switches()) { g_data = 1e18; switched_ = true; c_->computer_sound(*r, mode, filter_, true); }
        if (j_->stop) { restore(); return false; }
        keyed_ = true;
        c_->send_sound(*r, true);
        for (int i = 0; i < 10 && !j_->stop; i++) Sleep(20);   // relays
        return true;
    }
    void restore() { // back to receive and to the mode it was in: again and again until the radio answers
        const double t0 = u::mono_seconds();
        if (!keyed_ && !switched_) return;
        bool broke = false;
        while ((keyed_ || switched_) && u::mono_seconds() - t0 < 90) {
            try {
                if (auto r = s_.get()) {
                    if (keyed_) { c_->send_sound(*r, false); keyed_ = false; }
                    if (switched_) { c_->computer_sound(*r, mode, filter_, false); switched_ = false; }
                    break;
                }
            } catch (ModeError& e) {   // it receives again, in the wrong mode
                switched_ = false;
                stuck = true;
                j_->say(Str(e.what()) + " Choose " + mode + " on the radio.", true);
                break;
            } catch (std::exception&) {}
            broke = true;
            if (keyed_) { j_->last = true; j_->say("The connection to the radio broke. Look at the radio: stop it there if it still transmits.", true); }
            Sleep(200);
        }
        if (g_data > 0) g_data = u::mono_seconds() + 3;   // what the main window still reads late
        if (broke && !keyed_) j_->say("The connection to the radio broke while sending. It is back, and the radio receives again.", true);
        if (keyed_) j_->say("The radio did not answer any more. Make sure that it does not transmit.", true);
        keyed_ = switched_ = false;
    }
    Str mode;
    double mhz = 0;
    bool stuck = false;   // it did not go back to its mode
private:
    const std::shared_ptr<Job>& j_;
    const Send& s_;
    const RigCommands* c_;
    int filter_ = 0;
    bool keyed_ = false, switched_ = false, digital_ = true;
};

void send_message(const std::shared_ptr<Job>& j, const Send& s) {
    const RigCommands* c = s.cmds.get();
    Samples sound;
    Tone tone;
    OnAir radio(j, s);
    try {
        radio.check();
        const Str mode = radio.mode;
        const double mhz = radio.mhz;
        const double began = u::mono_seconds();
        for (;;) {
            j->act = SEND;
            j->at = 0;
            Str why;
            if (const Tone t = tone_now(); sound.empty() || t != tone) { tone = t; sound = shaped(s.raw, s.rate, t, s.volume); }   // moved in the pause
            {
                Player p(s.out, sound, s.rate);   // first, so that nothing transmits when the sound does not work
                if (j->stop) break;
                double air = 0;
                if (!radio.key()) break;
                j->count++;
                p.start();
                double asked = u::mono_seconds();
                while (!j->stop && !p.done()) {
                    j->at = (double)p.at() / s.rate;
                    j->peak = level_at(sound, p.at(), s.rate);
                    if (c && u::mono_seconds() - asked > 0.7) {   // turned to another frequency meanwhile?
                        asked = u::mono_seconds();
                        auto r = s.get();
                        if (!r) throw SoundError("The connection to the radio broke.");
                        double f = rig_mhz(*c, *r);
                        if (!air) air = f;
                        else if (std::fabs(f - air) > 5e-6) { why = "Stopped: the frequency was changed."; break; }
                    }
                    Sleep(15);
                }
                if (why.empty() && !j->stop && c) Sleep(60);   // the end of the sound is still on its way
            }
            radio.restore();
            if (radio.stuck) break;
            if (!why.empty()) { j->say(why); break; }
            if (j->stop) { j->say("Stopped."); break; }
            if (!j->pause) { j->say("Sent."); break; }
            if (j->last) { std::lock_guard<std::mutex> g(j->mx); if (j->text.empty()) j->text = "Repeating stopped: a callsign is being typed."; break; }
            // the pause: listen whether something else is wanted
            j->act = PAUSE;
            j->at = 0;
            j->peak = 0;
            j->len = j->pause;
            const double t0 = u::mono_seconds();
            double asked = t0 + 0.1;
            while (!j->stop && !j->last && why.empty() && u::mono_seconds() - t0 < j->pause) {
                j->len = j->pause;
                j->at = u::mono_seconds() - t0;
                if (u::mono_seconds() - began > repeat_limit()) { why = "Repeating stopped: the time limit was reached."; break; }
                if (c && u::mono_seconds() - asked > 0.3) {
                    auto r = s.get();
                    if (!r) throw SoundError("Repeating stopped: the connection to the radio broke.");
                    if (rig_sends(*c, *r)) why = "Repeating stopped: the radio was keyed.";
                    else if (std::fabs(rig_mhz(*c, *r) - mhz) > 5e-6) why = "Repeating stopped: the frequency was changed.";
                    else if (c->get_mode(*r).first != mode) why = "Repeating stopped: the mode was changed.";
                    asked = u::mono_seconds();
                }
                Sleep(15);
            }
            if (j->stop) { j->say("Stopped."); break; }
            if (j->last) { j->say("Repeating stopped: a callsign is being typed."); break; }
            if (!why.empty()) { j->say(why); break; }
            if (!j->pause) { j->say("Repeat is off."); break; }
            j->len = (double)s.raw.size() / s.rate;
        }
    } catch (std::exception& e) { j->say(e.what(), true); }
    radio.restore();
}

std::atomic<double> g_ear{1};                                  // Volume to Speaker
// Listening on this computer. The dials are heard at once: the message is worked out again meanwhile,
// and goes on from where it is.
void listen_here(const std::shared_ptr<Job>& j, const Samples& raw, int rate, const Device& d) {
    j->act = LISTEN;
    Tone tone = tone_now();
    Samples s = shaped(raw, rate, tone);
    std::future<Samples> next;
    const size_t step = rate / 50;                             // 20 ms
    Stream out(d, rate);
    size_t pos = 0;
    double moved = u::mono_seconds();
    long long heard = -1;
    double loud = g_ear;
    while (!j->stop) {
        if (!next.valid() && tone_now() != tone) { tone = tone_now(); next = std::async(std::launch::async, [&raw, rate, tone]() { return shaped(raw, rate, tone); }); }
        const bool ready = next.valid() && next.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        Samples was;
        if (ready) { was = std::move(s); s = next.get(); }
        while (pos < s.size() && out.queued() < 0.15) {
            Samples b(s.begin() + pos, s.begin() + std::min(s.size(), pos + step));
            for (size_t i = 0; i < b.size() && !was.empty(); i++) b[i] = (int16_t)std::lround(was[pos + i] + (b[i] - was[pos + i]) * (double)i / b.size());   // no click
            was.clear();
            const double to = g_ear;                           // glides there, without a click
            for (size_t i = 0; i < b.size(); i++) b[i] = (int16_t)std::lround(b[i] * (loud + (to - loud) * (double)i / b.size()));
            loud = to;
            out.put(b.data(), b.size());
            pos += b.size();
        }
        if (pos >= s.size()) out.flush();
        const double q = out.queued(), now = u::mono_seconds();
        const long long at = std::max(0LL, (long long)pos - (long long)(q * rate));
        if (at != heard) { heard = at; moved = now; }
        if (pos >= s.size() && q <= 0) { Sleep(80); break; }   // the end of the sound is still on its way
        if (now - moved > 4) throw SoundError("The sound output does not move: was it unplugged?");   // some need a second or two to wake up
        j->at = (double)at / rate;
        j->peak = level_at(s, at, rate);
        Sleep(10);
    }
    j->say(j->stop ? "Stopped." : "Played. Nothing was transmitted.");
}

// ---------------------------------------------------------------- the microphone, live
double talk_limit() {   // seconds on the air without a break; a test may ask for less
    const char* e = getenv("HAMLOG_VOICE_TALK_SECONDS");
    double v = e ? atof(e) : 0;
    return v > 0 && v < 180 ? v : 180;
}
struct Talk { Device mic; int how = HOLD, voice = 1200; double hang = 0.7; };
class Even {   // the voice about as loud as the messages, whatever the microphone gives
public:
    void run(std::vector<double>& p) {
        const size_t n = p.size();
        double e = 0;
        for (double x : p) e += x * x;
        const double rms = std::sqrt(e / std::max<size_t>(n, 1));
        if (rms > 150) {
            level_ = level_ <= 0 ? rms : level_ + (rms - level_) * (rms > level_ ? 0.2 : 0.02);
            if (rms > level_ / 4) want_ = std::clamp(2600 / level_, 0.2, 8.0);
        }
        const double step = (want_ - gain_) / std::max<size_t>(n, 1) * 0.3;
        for (size_t i = 0; i < n; i++) {
            gain_ += step;
            double v = p[i] * gain_;
            if (std::fabs(v) > 20000) v = (v > 0 ? 1 : -1) * (20000 + 9000 * std::tanh((std::fabs(v) - 20000) / 9000));   // soft, never clipped
            p[i] = v;
        }
    }
private:
    double level_ = 0, want_ = 1, gain_ = 1;
};
void send_live(const std::shared_ptr<Job>& j, const Send& s, const Talk& t) {
    OnAir radio(j, s);
    const size_t STEP = RATE / 50;                             // 20 ms
    Recorder mic(t.mic, RATE, 20, 60);                         // before the radio is keyed: the first syllable is kept
    std::unique_ptr<Stream> out;
    std::deque<Samples> before;                                // what was heard just before the voice was sure
    Even even;
    Equalizer eq(RATE);
    Compressor press(RATE);
    std::vector<double> d;
    Samples in;
    double since = 0, heard = 0;
    int loud = 0;
    bool slow = false;
    auto send = [&](Samples& b) {
        d.assign(b.begin(), b.end());
        eq.set(curve_now());                                   // its dials work while you speak
        eq.run(d);
        even.run(d);
        press.set(g_squeeze);
        press.run(d);
        const double v = j->volume;
        for (size_t i = 0; i < b.size(); i++) b[i] = (int16_t)std::lround(d[i] * v);
        j->peak = (int)(loudest(b.data(), b.size()) / std::max(v, 0.05));
        out->put(b.data(), b.size());
    };
    auto begin = [&]() {
        radio.check();
        out = std::make_unique<Stream>(s.out, RATE);
        if (!radio.key()) { out.reset(); return false; }
        j->act = LIVE;
        j->count++;
        since = heard = u::mono_seconds();
        for (auto& b : before) send(b);
        before.clear();
        return true;
    };
    auto end = [&]() {                                         // the last words are still on their way
        if (!out) return;
        out->flush();
        const double t0 = u::mono_seconds();
        while (!j->stop && out->queued() > 0 && u::mono_seconds() - t0 < 1.5) Sleep(5);
        if (!j->stop) Sleep(40);
        if (out->gaps > 3) slow = true;
        radio.restore();
        out.reset();
    };
    try {
        if (t.how == HOLD && !begin()) { j->say("Stopped."); return; }
        if (t.how == STREAM) { out = std::make_unique<Stream>(s.out, RATE); j->act = STREAMS; }
        if (t.how == VOX) j->act = WAIT;
        while (!j->stop && !j->release) {
            int peak = 0;
            mic.take(in, peak);
            if (mic.lost) { mic.lost = false; slow = true; }
            size_t at = 0;
            for (; at + STEP <= in.size(); at += STEP) {
                Samples b(in.begin() + at, in.begin() + at + STEP);
                const int top = loudest(b.data(), b.size());
                loud = top > t.voice ? std::min(loud + 1, 10) : std::max(loud - 1, 0);
                if (loud >= 3) heard = u::mono_seconds();
                if (out) {
                    if (top < t.voice / 3 && out->queued() > 0.12) continue;   // the delay of the beginning is made up in a pause
                    send(b);
                } else {
                    j->peak = top;
                    before.push_back(std::move(b));
                    if (before.size() > 20) before.pop_front();
                }
            }
            in.erase(in.begin(), in.begin() + at);
            const double now = u::mono_seconds();
            j->at = out ? now - since : 0;
            if (t.how == VOX && !out && loud >= 3) {
                auto r = s.cmds ? s.get() : nullptr;
                if (r && rig_sends(*s.cmds, *r)) loud = 0;      // the radio's own PTT is pressed
                else if (!begin()) break;
            } else if (t.how == VOX && out && now - heard > t.hang) {
                end();
                j->act = WAIT;
                loud = 0;
            }
            if (t.how != STREAM && out && now - since > talk_limit()) { end(); j->say(u::fmt("Stopped after %.0f seconds on the air.", talk_limit()), true); return; }
            Sleep(5);
        }
        end();
        if (slow) j->say("This computer was too slow at times, so your voice may have had gaps. Close other programs, or the scope in Rig Control.", true);
        else if (!radio.stuck) j->say(j->stop ? t.how == HOLD ? "Stopped." : "VOX is off." : "The radio receives.");
    } catch (std::exception& e) { j->say(e.what(), true); }
    radio.restore();
}

// ---------------------------------------------------------------- the dials
// Hold the left button and turn, or use the wheel over it; the arrow keys work too. It turns three quarters of a circle.
class Dial {
public:
    PaintBox box;
    int value = 0;
    void create(Window* w, const Str& name, int low, int high, int at, std::function<void()> moved) {
        low_ = low; high_ = high; value = at; moved_ = moved;
        box.create(w, WS_TABSTOP);
        SetWindowTextW(box.hwnd, u::W(name).c_str());
        box.cursor = LoadCursor(nullptr, IDC_HAND);
        box.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        box.click = [this](int x, int y) { SetCapture(box.hwnd); angle_ = degrees(value); grip_ = mouse(x, y).value_or(angle_); };
        box.move = [this](int x, int y) {
            if (GetCapture() != box.hwnd) return;
            const auto a = mouse(x, y);
            if (!a) return;
            angle_ = std::clamp(angle_ + std::remainder(*a - grip_, 360.0), -135.0, 135.0);
            grip_ = *a;
            turn(low_ + (int)std::lround((angle_ + 135) * (high_ - low_) / 270));
        };
        box.up = []() {};
        box.wheel = [this](int delta, bool) {
            wheel_ += delta;
            const int n = wheel_ / WHEEL_DELTA;
            wheel_ -= n * WHEEL_DELTA;
            if (n) turn(value + n);
        };
        box.key = [this](int vk) {
            if (vk == VK_UP || vk == VK_RIGHT) turn(value + 1);
            else if (vk == VK_DOWN || vk == VK_LEFT) turn(value - 1);
            else if (vk == VK_HOME) turn(low_);
            else if (vk == VK_END) turn(high_);
        };
    }
    bool wheel_over(const MSG& m) {                            // whichever box has the focus
        RECT r;
        if (!box.hwnd || !IsWindowEnabled(box.hwnd) || !GetWindowRect(box.hwnd, &r) || !PtInRect(&r, POINT{(short)LOWORD(m.lParam), (short)HIWORD(m.lParam)})) return false;
        box.wheel(GET_WHEEL_DELTA_WPARAM(m.wParam), false);
        return true;
    }
    void set(int v) { value = std::clamp(v, low_, high_); box.redraw(); }
    void enable(bool on) { if (!!IsWindowEnabled(box.hwnd) != on) { EnableWindow(box.hwnd, on); box.redraw(); } }
private:
    int low_ = 0, high_ = 1, wheel_ = 0;
    double angle_ = 0, grip_ = 0;                              // degrees from straight up: the dial, and the mouse that turns it
    std::function<void()> moved_;
    double degrees(double v) const { return (v - low_) * 270 / (high_ - low_) - 135; }
    void turn(int v) {
        v = std::clamp(v, low_, high_);
        if (v == value) return;
        set(v);
        moved_();
    }
    std::optional<double> mouse(int x, int y) const {
        RECT r;
        GetClientRect(box.hwnd, &r);
        const double dx = x - r.right / 2.0, dy = r.bottom / 2.0 - y;
        if (std::hypot(dx, dy) < S(4)) return std::nullopt;   // on the axis there is no direction
        return std::atan2(dx, dy) * 57.29578;
    }
    void draw(Graphics& g, int w, int h) {
        auto col = [](COLORREF c) { return Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); };
        g.Clear(col(theme.bg));
        const bool on = IsWindowEnabled(box.hwnd), focus = GetFocus() == box.hwnd;
        const REAL s = (REAL)S(100) / 100, r = std::min(w, h) / 2.0f - 2 * s;
        const PointF mid(w / 2.0f, h / 2.0f);
        const double now = degrees(value), zero = degrees(0);
        auto at = [&](REAL rad) { const double a = now / 57.29578; return PointF(mid.X + rad * (REAL)std::sin(a), mid.Y - rad * (REAL)std::cos(a)); };
        const Color rest = col(mix(theme.bg, theme.text, on ? 0.35 : 0.2)), used(255, 0x00, 0x78, 0xd4);
        const RectF ring(mid.X - r + 2 * s, mid.Y - r + 2 * s, 2 * r - 4 * s, 2 * r - 4 * s);
        Pen dim(rest, 3 * s), lit(on ? used : col(mix(theme.bg, theme.text, 0.45)), 3 * s);
        g.DrawArc(&dim, ring, 135, 270);
        if (value) g.DrawArc(&lit, ring, (REAL)(std::min(now, zero) - 90), (REAL)std::fabs(now - zero));   // from 0 to where it stands
        const REAL k = r - 6 * s;
        LinearGradientBrush body(PointF(0, mid.Y - k - 1), PointF(0, mid.Y + k + 1), on ? Color(255, 0x6a, 0x72, 0x7c) : col(mix(theme.bg, theme.text, 0.3)), on ? Color(255, 0x30, 0x36, 0x3e) : col(mix(theme.bg, theme.text, 0.4)));
        g.FillEllipse(&body, RectF(mid.X - k, mid.Y - k, 2 * k, 2 * k));
        Pen edge(focus ? used : on ? Color(255, 0x20, 0x24, 0x2a) : rest, (focus ? 2 : 1) * s), mark(on ? Color(255, 255, 255, 255) : col(theme.bg), 2.5f * s);
        g.DrawEllipse(&edge, RectF(mid.X - k, mid.Y - k, 2 * k, 2 * k));
        mark.SetStartCap(LineCapRound);
        mark.SetEndCap(LineCapRound);
        g.DrawLine(&mark, at(k * 0.35f), at(k - 3 * s));
    }
};

// ---------------------------------------------------------------- the window
class VoiceKey;
VoiceKey* g_win = nullptr;

class VoiceKey : public Window, public Keyer {
public:
    explicit VoiceKey(App* app) : app_(app) {
        g_win = this;
        create("Voice Key", 760, 680, nullptr, true, false, 700, 712);
        // Always in front of the main window, and minimized with it. It keeps its own button on the taskbar.
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_APPWINDOW);
        SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT, (LONG_PTR)app->hwnd);
        root.margin = S(8);
        root.vgap = S(4);
        root.col_weight(0, 1);

        Grid* d = root.add_grid(0, 0, EW);
        d->hgap = S(8);
        d->vgap = S(3);
        d->col_weight(1, 1);
        int row = 0;
        auto pick = [&](const Str& t, HWND& h, const char* key) {
            d->add(label(t), row, 0, text_w("Volume to Speaker") + S(6), line_h(), W_);
            h = combo({}, false, "", [this, &h, key]() { chosen(h, key); });
            d->add(h, row++, 1, S(400), edit_h(), EW);
        };
        pick("Microphone", mic_, "voicekey_mic");
        auto slide = [&](const Str& t, HWND& h, HWND& l, int at) {
            d->add(label(t), row, 0, text_w("Volume to Speaker") + S(6), line_h(), W_);
            Grid* g = d->add_grid(row++, 1, EW);
            g->col_weight(0, 1);
            h = make(TRACKBAR_CLASSW, "", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS);
            SendMessageW(h, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
            SendMessageW(h, TBM_SETPAGESIZE, 0, 10);
            SendMessageW(h, TBM_SETPOS, TRUE, at);
            g->add(h, 0, 0, S(140), edit_h(), EW);
            l = label("", nullptr, SS_CENTERIMAGE | SS_RIGHT);
            g->add(l, 0, 1, text_w("muted ") + S(6), edit_h(), E_);
        };
        int lines = 0;
        auto line = [&](Grid* g, int at, int columns, int thick) {
            PaintBox& b = line_box_[lines++];
            b.create(this);
            b.paint = [thick](Graphics& gr, int, int) {
                const COLORREF c = mix(theme.bg, theme.text, thick > 1 ? 0.6 : 0.35);
                gr.Clear(Color(255, GetRValue(c), GetGValue(c), GetBValue(c)));
            };
            g->add(b.hwnd, at, 0, S(100), S(thick), EW, columns);
        };
        slide("Recording level", lev_, lev_lbl_, 0);
        line(d, row++, 2, 1);
        pick("To Radio", radio_, "voicekey_radio");
        slide("Volume to Radio", vol_, vol_lbl_, (int)std::clamp<long long>(u::to_int(setting("voicekey_volume")).value_or(50), 0, 100));
        line(d, row++, 2, 1);
        pick("To Speaker", ear_, "voicekey_listen");
        slide("Volume to Speaker", ear_vol_, ear_vol_lbl_, (int)std::clamp<long long>(u::to_int(setting("voicekey_listen_volume")).value_or(100), 0, 100));
        line(d, row++, 3, 1);
        equalizer(d, row++);
        line(d, row++, 3, 4);
        meter_.create(this);
        meter_.paint = [this](Graphics& gr, int w, int h) { draw_meter(gr, w, h); };
        d->add(meter_.hwnd, 0, 2, S(236), S(116), NSEW, 1, 8, {S(6), 0, 0, 0});

        Grid* o = root.add_grid(1, 0, EW);
        o->hgap = S(8);
        o->col_weight(4, 1);
        repeat_ = check("Repeat (F12)", setting("voicekey_repeat") == "1", [this]() { save("voicekey_repeat", checked(repeat_) ? "1" : "0"); pause_now(); });
        o->add(repeat_, 0, 0, text_w("Repeat (F12)") + S(26), edit_h(), W_);
        o->add(label("Pause"), 0, 1, text_w("Pause"), line_h(), W_);
        Str p = setting("voicekey_pause");
        pause_ = combo({"3 seconds", "5 seconds", "10 seconds"}, false, (p == "3" || p == "10" ? p : Str("5")) + " seconds", [this]() { save("voicekey_pause", std::to_string(pause())); pause_now(); });
        o->add(pause_, 0, 2, edit_w(12), edit_h(), W_);
        g_digital = setting("voicekey_digital") != "0";
        digital_ = check("Digital", g_digital, [this]() { g_digital = checked(digital_); save("voicekey_digital", g_digital ? "1" : "0"); });
        o->add(digital_, 0, 3, text_w("Digital") + S(26), edit_h(), W_, 1, 1, {S(6), 0, 0, 0});
        const Str hint = "F1 to F10: Over the Radio    F11: PTT";
        o->add(label(hint, f_small), 0, 4, text_w(hint, f_small) + S(6), line_h(), E_);
        volume_moved(false);
        ear_volume_moved(false);
        eq_moved(false);
        squeeze_moved(false);

        Grid* g = root.add_grid(2, 0, NSEW);
        g->hgap = S(8);
        g->vgap = S(2);
        g->col_weight(1, 1);
        for (int i = 1; i <= MESSAGES; i++) {
            play_[i] = button(u::fmt("Play %d (F%d)", i, i), [this, i]() { play(i); });
            g->add(play_[i], i - 1, 0, button_w("Play 10 (F10)") + S(6), button_h(), W_);
            name_[i] = edit(setting(u::fmt("voicekey_name_%d", i)));
            SendMessageW(name_[i], EM_SETLIMITTEXT, 60, 0);
            on_command(name_[i], [this, i](int code) { if (code == EN_KILLFOCUS) keep_name(i); });
            g->add(name_[i], i - 1, 1, S(200), edit_h(), EW);
            time_[i] = label("", nullptr, SS_RIGHT);
            g->add(time_[i], i - 1, 2, text_w("0:00.0"), line_h(), W_);
            rec_[i] = button("Record", [this, i]() { record(i); });
            g->add(rec_[i], i - 1, 3, button_w("Record"), button_h(), W_);
            hear_[i] = button("Listen", [this, i]() { listen(i); });
            g->add(hear_[i], i - 1, 4, button_w("Listen"), button_h(), W_);
        }
        Grid* b = root.add_grid(3, 0, EW);
        b->hgap = S(8);
        b->col_weight(0, 1);
        state_.create(this);
        state_.paint = [this](Graphics& gr, int w, int h) { draw(gr, w, h); };
        b->add(state_.hwnd, 0, 0, S(400), S(34), EW);
        stop_ = button("Stop (Esc)", [this]() { stop_now(); }, true);
        b->add(stop_, 0, 1, button_w("Stop (Esc)") + S(20), S(34), W_);

        HMENU bar = CreateMenu(), m = CreatePopupMenu(), del = CreatePopupMenu();
        for (int i = 1; i <= MESSAGES; i++) { AppendMenuW(del, MF_STRING, 400 + i, u::W(u::fmt("Message %d...", i)).c_str()); on_menu(400 + i, [this, i]() { remove(i); }); }
        for (int k = 0; k < 2; k++) {
            HMENU cut = CreatePopupMenu();
            for (int i = 1; i <= MESSAGES; i++) { AppendMenuW(cut, MF_STRING, 440 + k * 20 + i, u::W(u::fmt("Message %d...", i)).c_str()); on_menu(440 + k * 20 + i, [this, i, k]() { strip_asked(i, k == 0); }); }
            AppendMenuW(m, MF_POPUP, (UINT_PTR)cut, k ? L"Remove silence at the end" : L"Remove silence at the beginning");
        }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)del, L"Delete a recording");
        AppendMenuW(m, MF_STRING, 420, L"Look for sound devices again");
        AppendMenuW(m, MF_STRING, 421, L"Open the folder with the recordings");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 422, L"Close");
        on_menu(420, [this]() { fill(); say("The lists of sound devices are up to date."); });
        on_menu(421, []() { u::make_dirs(dir()); u::open_shell(dir()); });
        on_menu(422, [this]() { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"Recordings");
        vox_menu_ = CreatePopupMenu();
        for (int i = 0; i < 3; i++) { AppendMenuW(vox_menu_, MF_STRING, 480 + i, PRESETS[i].text); on_menu(480 + i, [this, i]() { preset(i); }); }
        HMENU own = CreatePopupMenu();
        AppendMenuW(own, MF_STRING, 484, L"Set");
        AppendMenuW(own, MF_STRING, 485, L"Recall");
        on_menu(484, [this]() { own_set(); });
        on_menu(485, [this]() { own_recall(); });
        AppendMenuW(vox_menu_, MF_POPUP, (UINT_PTR)own, L"User Defined");
        AppendMenuW(vox_menu_, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(vox_menu_, MF_STRING, 430, L"VOX off: hold F11 to talk");
        AppendMenuW(vox_menu_, MF_STRING, 431, L"VOX by OpenLogBook: your voice turns the transmitter on");
        AppendMenuW(vox_menu_, MF_STRING, 432, L"VOX of the radio: the microphone is always sent to it");
        AppendMenuW(vox_menu_, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 3; i++) AppendMenuW(vox_menu_, MF_STRING, 433 + i, VOICES[i].text);
        AppendMenuW(vox_menu_, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 3; i++) AppendMenuW(vox_menu_, MF_STRING, 436 + i, HANGS[i].text);
        for (int i = 0; i < 3; i++) {
            on_menu(430 + i, [this, i]() { set_vox(i); });
            on_menu(433 + i, [this, i]() { save("voicekey_vox_voice", std::to_string(i)); vox_again(); });
            on_menu(436 + i, [this, i]() { save("voicekey_vox_hang", std::to_string(i)); vox_again(); });
        }
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)vox_menu_, L"Microphone");
        SetMenu(hwnd, bar);
        vox_checks();
        preset_checks();

        fill();
        for (int i = 1; i <= MESSAGES; i++) show_time(i);
        say("Press Record beside a message to record it, and Play to send it over the radio.");
        on_close = [this]() { finish(); return true; };
        on_destroy = [this]() { finish(); if (g_win == this) { g_win = nullptr; keyer_closed(app_, this); } };
        destroy_later();
        show();
        set_timer(80, [this]() { tick(); });
        set_timer(40, [this]() { swing(); });
        tick();
    }
    void finish() {
        for (int i = 1; i <= MESSAGES && IsWindow(name_[1]); i++) keep_name(i);
        keep_eq();
        next_ = nullptr;
        vox_ = 0;
        held_ = false;
        halt(8);
    }
    void halt(double secs) {   // everything stops; back when the radio receives again, or after so long
        if (!job_) return;
        job_->stop = true;
        double t = u::mono_seconds();
        while (!job_->done && u::mono_seconds() - t < secs) Sleep(10);
    }
    bool busy() const { return job_ && !job_->done; }
    bool sending() const override { return busy() && (job_->act == SEND || job_->act == PAUSE || job_->act == LIVE); }
    void receive() override { if (!busy() || job_->act == RECORD || job_->act == LISTEN) return; vox_ = 0; next_ = nullptr; vox_checks(); halt(5); }
    void leave() override { finish(); if (hwnd) DestroyWindow(hwnd); }
    // F11: transmits while it is held, and no longer than OpenLogBook is the program in front
    void talk(bool down) override {
        if (down == held_) return;
        held_ = down;
        if (!down) {
            if (busy() && job_->how == HOLD) job_->release = true;
            else if (next_live_) next_ = nullptr;
            next_live_ = false;
            return;
        }
        if (busy()) {
            if (job_->act == RECORD) { say("Stop the recording first."); return; }
            job_->stop = true;
            next_live_ = true;
            next_ = [this]() { next_live_ = false; if (held_) go_live(HOLD); };
        } else go_live(HOLD);
    }
    void typed() override { if (sending() && job_->how == MESSAGE && job_->pause) job_->last = true; }
    void press(int i) override {   // F1 to F10: the same key again stops it
        if (sending() && job_->message == i && !job_->stop) stop_now();
        else play(i);
    }
    void press_listen(int i) override { listen(i); }
    void toggle_repeat() override {
        SendMessageW(repeat_, BM_SETCHECK, checked(repeat_) ? BST_UNCHECKED : BST_CHECKED, 0);
        save("voicekey_repeat", checked(repeat_) ? "1" : "0");
        pause_now();
        if (!busy()) say(checked(repeat_) ? "Repeat is on." : "Repeat is off.");
    }
    void stop_now() override {
        next_ = nullptr;
        if (busy() && job_->how > HOLD) { vox_ = 0; vox_checks(); }   // VOX does not begin again by itself
        if (busy()) job_->stop = true;
        else say("Nothing is playing.");
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_MOUSEWHEEL) {
            if (dial_.wheel_over(m)) return true;
            for (auto& d : eq_) if (d.wheel_over(m)) return true;
        }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE && (m.hwnd == hwnd || IsChild(hwnd, m.hwnd))) {
            for (HWND c : {mic_, radio_, ear_, pause_}) if (SendMessageW(c, CB_GETDROPPEDSTATE, 0, 0)) return false;
            stop_now();
            return true;
        }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_HSCROLL && lev_ && (HWND)lp == lev_) { mic_level_.set((int)SendMessageW(lev_, TBM_GETPOS, 0, 0)); show_level(); return 0; }
        if (msg == WM_HSCROLL && vol_ && (HWND)lp == vol_) { volume_moved(LOWORD(wp) != TB_THUMBTRACK); return 0; }
        if (msg == WM_HSCROLL && ear_vol_ && (HWND)lp == ear_vol_) { ear_volume_moved(LOWORD(wp) != TB_THUMBTRACK); return 0; }
        if ((msg == WM_DEVICECHANGE || (msg == WM_POWERBROADCAST && wp == PBT_APMRESUMEAUTOMATIC)) && !busy() && mic_) { if (refill_) kill_timer(refill_); refill_ = after(800, [this]() { refill_ = 0; if (!busy()) fill(); }); }
        return Window::handle(msg, wp, lp);
    }

private:
    App* app_;
    HWND mic_ = nullptr, radio_ = nullptr, ear_ = nullptr, repeat_ = nullptr, pause_ = nullptr, digital_ = nullptr, vol_ = nullptr, vol_lbl_ = nullptr, ear_vol_ = nullptr, ear_vol_lbl_ = nullptr, lev_ = nullptr, lev_lbl_ = nullptr, stop_ = nullptr;
    int eq_wait_ = 0;
    Str eq_text_;
    Dial eq_[BANDS], dial_;
    HWND eq_db_[BANDS]{}, eq_hz_[BANDS]{}, eq_on_ = nullptr, eq_flat_ = nullptr;
    HWND play_[MESSAGES + 1]{}, name_[MESSAGES + 1]{}, time_[MESSAGES + 1]{}, rec_[MESSAGES + 1]{}, hear_[MESSAGES + 1]{};
    PaintBox state_, meter_, line_box_[4];
    HWND dial_lbl_ = nullptr;
    MicLevel mic_level_;
    Awake awake_;
    double over_ = 0, level_read_ = 0;
    int shown_ = -1;                                // what the meter says it shows
    double needle_ = 0;                             // 0 to 1 over the scale
    std::vector<Device> in_, out_;
    std::shared_ptr<Job> job_;
    std::function<void()> next_;                    // to do when the present thing has stopped
    bool wrong_ = false, was_busy_ = true;
    int refill_ = 0;
    Str line_;
    HMENU vox_menu_ = nullptr;
    double said_ = 0;
    int vox_ = 0, asking_ = 0;                      // 0 off, 1 OpenLogBook's, 2 the radio's; off each time the window opens
    bool held_ = false, next_live_ = false;         // F11
    struct Level { const wchar_t* text; double v; };
    static constexpr Level VOICES[3] = {{L"Sensitivity: low, for a noisy room", 4000}, {L"Sensitivity: medium", 1500}, {L"Sensitivity: high, for a soft voice", 500}};
    static constexpr Level HANGS[3] = {{L"Back to receive after 0.4 seconds of silence", 0.4}, {L"Back to receive after 0.7 seconds", 0.7}, {L"Back to receive after 1.5 seconds", 1.5}};
    // The presets: the equalizer and the compression, nothing else. The numbers are also in the guide, "Sounding good on the air"
    struct Preset { const wchar_t* text; Curve curve; int squeeze; const char* filter; };
    static constexpr Preset PRESETS[3] = {{L"SSB, every day", {-12, -6, -2, 0, 3, 4, 0}, 7, "300 to 2,700 Hz"}, {L"SSB, weak signal or contest", {-12, -12, -4, 0, 4, 6, 0}, 9, "500 to 2,500 Hz"}, {L"SSB, fuller sound", {-3, 0, -2, 0, 2, 2, 1}, 5, "100 to 2,900 Hz"}};
    Str sound_text() const {                        // as User Defined keeps it: on, compression, the seven dials
        Str t = Str(checked(eq_on_) ? "1" : "0") + "," + std::to_string(dial_.value);
        for (auto& d : eq_) t += "," + std::to_string(d.value);
        return t;
    }
    void apply(bool on, int squeeze, const Curve& c) {
        SendMessageW(eq_on_, BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
        save("voicekey_eq_on", on ? "1" : "0");
        for (int i = 0; i < BANDS; i++) eq_[i].set(c[i]);
        dial_.set(squeeze);
        squeeze_moved(true);
        eq_moved(true);
    }
    void preset(int i) {
        const Preset& p = PRESETS[i];
        apply(true, p.squeeze, p.curve);
        say(u::N(p.text) + ": set. The radio's transmit filter for it: " + p.filter + ".");
    }
    void own_set() {
        const Str now = sound_text(), was = setting("voicekey_own_sound");
        if (now != was && !was.empty()) {
            asking_++;                              // no VOX meanwhile
            const bool yes = ask(this, "User Defined holds other settings already.\n\nReplace them with the present equalizer and compression?");
            if (g_win != this) return;
            asking_--;
            if (!yes) return;
        }
        save("voicekey_own_sound", now);
        preset_checks();
        say("The present equalizer and compression are kept as User Defined.");
    }
    void own_recall() {
        const StrVec v = u::split(setting("voicekey_own_sound"), ',');
        if ((int)v.size() != BANDS + 2) { say("Nothing is kept yet. Choose Microphone > User Defined > Set first."); return; }
        auto num = [&](int i) { return (int)u::to_int(v[i]).value_or(0); };
        Curve c;
        for (int i = 0; i < BANDS; i++) c[i] = num(i + 2);
        apply(num(0) != 0, num(1), c);
        say("User Defined: set.");
    }
    void preset_checks() {                          // a mark at the one that is set now
        if (!vox_menu_ || !IsMenu(vox_menu_)) return;
        const Str now = sound_text(), own = setting("voicekey_own_sound");
        for (int i = 0; i < 3; i++) {
            Str t = "1," + std::to_string(PRESETS[i].squeeze);
            for (int x : PRESETS[i].curve) t += "," + std::to_string(x);
            CheckMenuItem(vox_menu_, 480 + i, MF_BYCOMMAND | (t == now ? MF_CHECKED : MF_UNCHECKED));
        }
        CheckMenuItem(vox_menu_, 485, MF_BYCOMMAND | (own == now ? MF_CHECKED : MF_UNCHECKED));
        EnableMenuItem(vox_menu_, 485, MF_BYCOMMAND | (own.empty() ? MF_GRAYED : MF_ENABLED));
    }
    int choice(const char* k) const { return (int)std::clamp<long long>(u::to_int(setting(k)).value_or(1), 0, 2); }
    void vox_checks() {
        if (!vox_menu_ || !IsMenu(vox_menu_)) return;
        CheckMenuRadioItem(vox_menu_, 430, 432, 430 + vox_, MF_BYCOMMAND);
        CheckMenuRadioItem(vox_menu_, 433, 435, 433 + choice("voicekey_vox_voice"), MF_BYCOMMAND);
        CheckMenuRadioItem(vox_menu_, 436, 438, 436 + choice("voicekey_vox_hang"), MF_BYCOMMAND);
    }
    void set_vox(int v) {
        vox_ = v;
        vox_checks();
        if (busy() && job_->how > HOLD) job_->stop = true;    // tick() begins the new one
        else if (!busy()) { if (v) go_vox(); else say("VOX is off. Hold F11 to talk."); }
    }
    void vox_again() { vox_checks(); if (busy() && job_->how == VOX) job_->stop = true; }
    void go_vox() { if (!go_live(vox_ == 1 ? VOX : STREAM)) { vox_ = 0; vox_checks(); } }
    bool make_way(std::function<void()> f) {                  // VOX rests while something else is done
        if (!busy() || job_->how < HOLD) return false;
        job_->stop = true;
        next_ = f;
        return true;
    }
    bool to_radio(Send& s) {
        auto d = device(radio_);
        if (!d) { say("Choose the sound output that goes to the radio first.", true); return false; }
        if (app_->rig_left_alone()) { say("An external program has the radio. Turn off Tools > External Logging first.", true); return false; }
        if (rig_panel_busy()) { say("Rig Control is transmitting, or saving or loading settings. Wait until it is done.", true); return false; }
        s.out = *d;
        s.get = [a = app_]() { return a->rig_now(); };
        return true;
    }
    bool radio_there(Send& s) {
        Str kind, model;
        int power = 0;
        if (!rig_chosen(app_, kind, model, power)) return true;
        s.cmds = std::make_shared<RigCommands>(model, kind, power);
        if (!app_->rig_now()) { say("The radio is not connected, so nothing was sent.", true); return false; }
        return true;
    }
    bool go_live(How how) {
        Send s;
        Talk t;
        auto m = device(mic_);
        if (!m) { say("Choose the microphone first.", true); return false; }
        if (!to_radio(s) || (how != STREAM && !radio_there(s))) return false;
        t.mic = *m;
        t.how = how;
        t.voice = (int)VOICES[choice("voicekey_vox_voice")].v;
        t.hang = HANGS[choice("voicekey_vox_hang")].v;
        begin(0, 0, [s, t](const std::shared_ptr<Job>& j) { send_live(j, s, t); }, how);
        return true;
    }
    bool still_held() const {   // the key-up goes elsewhere when another window comes to the front
        if (!test_dir().empty()) return !u::file_exists(u::path_join(test_dir(), "let_go"));
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        return pid == GetCurrentProcessId() && (GetAsyncKeyState(VK_F11) & 0x8000) && IsWindowEnabled(app_->hwnd);
    }

    Str setting(const Str& k) const { return u::get(app_->settings, k); }
    void save(const Str& k, const Str& v) {
        if (setting(k) == v) return;
        app_->settings[k] = v;
        app_->log->set_settings({{k, v}});
    }
    static Str dir() { return u::path_join(u::data_dir(), "Voice Key"); }
    static Str file(int i) { return u::path_join(dir(), u::fmt("Message %d.wav", i)); }
    void keep_name(int i) { save(u::fmt("voicekey_name_%d", i), u::trim(text(name_[i]))); }
    int pause() const { int i = (int)SendMessageW(pause_, CB_GETCURSEL, 0, 0); return i == 0 ? 3 : i == 2 ? 10 : 5; }
    void pause_now() { if (sending()) job_->pause = checked(repeat_) ? pause() : 0; }   // also for what plays now
    void show_level() {
        bool muted = false;
        int v = mic_level_.get(muted);
        ui::enable(lev_, v >= 0);
        set_text(lev_lbl_, v < 0 ? "--" : muted ? "muted" : u::fmt("%d %%", v));
        if (v >= 0 && GetCapture() != lev_ && SendMessageW(lev_, TBM_GETPOS, 0, 0) != v) SendMessageW(lev_, TBM_SETPOS, TRUE, v);
    }
    static double part_of(int peak) { return peak < 1 ? 0 : std::clamp((20 * std::log10(peak / 32768.0) + 40) / 40, 0.0, 1.0); }   // -40 to 0 dB
    void swing() {
        const int act = busy() ? job_->act.load() : IDLE;
        const int peak = act == IDLE || act == PAUSE ? 0 : job_->peak.load();   // at rest until something is recorded or played
        const double to = part_of(peak), was = needle_, now = u::mono_seconds();
        needle_ = to > needle_ ? needle_ + (to - needle_) * 0.55 : std::max(to, needle_ - 0.035);   // quick up, slow down, like a real one
        const bool lamp = now < over_;
        if (peak >= 32000) over_ = now + 1.5;
        if (std::fabs(needle_ - was) > 0.001 || lamp != (now < over_) || act != shown_) { shown_ = act; meter_.redraw(); }
    }
    void draw_meter(Graphics& g, int w, int h) {
        const REAL s = (REAL)S(100) / 100;
        const int act = busy() ? job_->act.load() : IDLE;
        g.Clear(Color(255, 0x3a, 0x40, 0x48));
        RectF face(4 * s, 4 * s, w - 8 * s, h - 8 * s);
        LinearGradientBrush paper(PointF(0, face.Y - 1), PointF(0, face.GetBottom() + 1), Color(255, 0xff, 0xfa, 0xe6), Color(255, 0xf0, 0xe2, 0xb8));
        g.FillRectangle(&paper, face);
        g.SetClip(face);
        const REAL half = 0.80f, r = std::min((w - 44 * s) / (2 * std::sin(half)), h * 1.15f);   // the scale is an arc of 2 * half
        const PointF hub(w / 2.0f, std::max(30 * s + r, h - 18 * s));   // a high face shows where the needle turns
        auto at = [&](double part, REAL rad) { double a = (part * 2 - 1) * half; return PointF(hub.X + rad * (REAL)std::sin(a), hub.Y - rad * (REAL)std::cos(a)); };
        auto arc = [&](double a, double b, Color c, REAL wide) {
            Pen p(c, wide);
            g.DrawArc(&p, RectF(hub.X - r, hub.Y - r, 2 * r, 2 * r), (REAL)((a * 2 - 1) * half * 57.29578) - 90, (REAL)((b - a) * 2 * half * 57.29578));
        };
        auto db = [](double x) { return (x + 40) / 40; };
        arc(0, db(-18), Color(255, 0x30, 0x30, 0x30), 2 * s);
        arc(db(-18), db(-6), Color(255, 0x2e, 0x8b, 0x3a), 5 * s);
        arc(db(-6), db(-3), Color(255, 0xd8, 0x8a, 0x00), 5 * s);
        arc(db(-3), 1, Color(255, 0xc6, 0x20, 0x20), 5 * s);
        Font small(L"Segoe UI", 10 * s, FontStyleRegular, UnitPixel), name(L"Segoe UI", 12 * s, FontStyleBold, UnitPixel);
        SolidBrush ink(Color(255, 0x30, 0x30, 0x30)), red(Color(255, 0xc6, 0x20, 0x20));
        StringFormat mid;
        mid.SetAlignment(StringAlignmentCenter);
        mid.SetLineAlignment(StringAlignmentCenter);
        for (int x : {-40, -30, -20, -10, -6, -3, 0}) {
            Pen p(x >= -3 ? Color(255, 0xc6, 0x20, 0x20) : Color(255, 0x30, 0x30, 0x30), 1.5f * s);
            g.DrawLine(&p, at(db(x), r), at(db(x), r + 6 * s));
            std::wstring t = std::to_wstring(x);
            PointF c = at(db(x), r + 14 * s);
            g.DrawString(t.c_str(), -1, &small, RectF(c.X - 16 * s, c.Y - 8 * s, 32 * s, 16 * s), &mid, x >= -3 ? &red : &ink);
        }
        const Str t = act == SEND || act == LIVE || act == STREAMS ? "To Radio" : act == WAIT ? "Microphone" : act == LISTEN ? "Listening" : act == RECORD ? "Recording" : "Level";
        g.DrawString(u::W(t).c_str(), -1, &name, RectF(0, h * 0.60f, (REAL)w, 18 * s), &mid, &ink);
        g.DrawString(L"dB", -1, &small, RectF(0, h * 0.60f + 15 * s, (REAL)w, 14 * s), &mid, &ink);
        Pen shade(Color(60, 0, 0, 0), 2.5f * s), hand(Color(255, 0x18, 0x18, 0x18), 2 * s);
        PointF tip = at(needle_, r + 3 * s), foot = at(needle_, 10 * s);
        g.DrawLine(&shade, PointF(foot.X + 2 * s, foot.Y + 2 * s), PointF(tip.X + 2 * s, tip.Y + 2 * s));
        g.DrawLine(&hand, foot, tip);
        if (hub.Y < h) {
            SolidBrush cap(Color(255, 0x18, 0x18, 0x18));
            g.FillEllipse(&cap, RectF(hub.X - 9 * s, hub.Y - 9 * s, 18 * s, 18 * s));
        }
        const bool over = u::mono_seconds() < over_;
        SolidBrush lamp(over ? Color(255, 0xff, 0x20, 0x10) : Color(255, 0x8a, 0x50, 0x48));
        g.FillEllipse(&lamp, RectF(w - 24 * s, h - 24 * s, 11 * s, 11 * s));
        g.DrawString(L"PEAK", -1, &small, RectF(w - 64 * s, h - 26 * s, 40 * s, 15 * s), &mid, &ink);
        g.ResetClip();
    }
    void say(const Str& s, bool wrong = false) { line_ = s; wrong_ = wrong; said_ = u::mono_seconds(); state_.redraw(); }
    void ear_volume_moved(bool keep) {
        const int v = (int)SendMessageW(ear_vol_, TBM_GETPOS, 0, 0);
        set_text(ear_vol_lbl_, u::fmt("%d %%", v));
        g_ear = v / 100.0;                                     // also for what plays now
        if (keep) save("voicekey_listen_volume", std::to_string(v));
    }
    void volume_moved(bool keep) {
        int v = (int)SendMessageW(vol_, TBM_GETPOS, 0, 0);
        set_text(vol_lbl_, u::fmt("%d %%", v));
        if (job_) job_->volume = v / 100.0;
        if (keep) save("voicekey_volume", std::to_string(v));
    }
    void equalizer(Grid* d, int row) {   // seven dials side by side, the low notes on the left
        Grid* all = d->add_grid(row, 0, EW, 3);
        all->hgap = S(8);
        all->col_weight(2, 1);
        compression(all->add_grid(0, 0, W_));
        Grid* left = all->add_grid(0, 1, W_);
        left->vgap = S(6);
        eq_on_ = check("Equalizer", setting("voicekey_eq_on") != "0", [this]() { save("voicekey_eq_on", checked(eq_on_) ? "1" : "0"); eq_moved(false); });
        left->add(eq_on_, 0, 0, text_w("Equalizer") + S(26), edit_h(), W_);
        eq_flat_ = button("Flat", [this]() { for (auto& d : eq_) d.set(0); eq_moved(true); });
        left->add(eq_flat_, 1, 0, button_w("Flat"), button_h(), W_);
        Grid* g = all->add_grid(0, 2, EW);
        const StrVec was = u::split(setting("voicekey_eq"), ',');
        for (int i = 0; i < BANDS; i++) {
            g->col_weight(3 * i, 1);                           // the dial in the middle of its column
            g->col_weight(3 * i + 2, 1);
            const Str hz = BAND_HZ[i] < 1000 ? u::fmt("%d Hz", BAND_HZ[i]) : u::fmt("%.1f kHz", BAND_HZ[i] / 1000.0);
            eq_db_[i] = label("", f_small, SS_CENTER);
            g->add(eq_db_[i], 0, 3 * i, text_w("3.0 kHz", f_small) + S(4), line_h(f_small), EW, 3);
            eq_[i].create(this, hz, -MOST, MOST, (int)std::clamp<long long>(i < (int)was.size() ? u::to_int(was[i]).value_or(0) : 0, -MOST, MOST), [this]() { eq_moved(true); });
            g->add(eq_[i].box.hwnd, 1, 3 * i + 1, S(48), S(48), 0);
            eq_hz_[i] = label(hz, f_small, SS_CENTER);
            g->add(eq_hz_[i], 2, 3 * i, text_w("3.0 kHz", f_small) + S(4), line_h(f_small), EW, 3);
        }
    }
    void compression(Grid* g) {
        const Str name = "Compression";
        const int wide = text_w(name, f_small) + S(8);
        g->col_weight(0, 1);                                   // the dial in the middle
        g->col_weight(2, 1);
        g->add(label(name, f_small, SS_CENTER), 0, 0, wide, line_h(f_small), EW, 3);
        dial_.create(this, name, 0, SQUEEZE_MOST, squeeze_now(), [this]() { squeeze_moved(true); });
        g->add(dial_.box.hwnd, 1, 1, S(48), S(48), 0);
        dial_lbl_ = label("", f_small, SS_CENTER);
        g->add(dial_lbl_, 2, 0, wide, line_h(f_small), EW, 3);
    }
    int squeeze_now() const { return (int)std::clamp<long long>(u::to_int(setting("voicekey_compression")).value_or(0), 0, SQUEEZE_MOST); }
    void squeeze_moved(bool keep) {
        g_squeeze = dial_.value;                               // also for what plays now
        set_text(dial_lbl_, dial_.value ? u::fmt("%d dB", dial_.value) : Str("Off"));
        preset_checks();
        if (keep) keep_soon();
    }
    void eq_moved(bool keep) {
        const bool on = checked(eq_on_);
        Str all;
        for (int i = 0; i < BANDS; i++) {
            const int db = eq_[i].value;
            g_curve[i] = on ? db : 0;
            const Str t = db ? u::fmt("%+d dB", db) : Str("0 dB");
            if (text(eq_db_[i]) != t) set_text(eq_db_[i], t);
            eq_[i].enable(on);
            for (HWND h : {eq_db_[i], eq_hz_[i]}) ui::enable(h, on);
            all += (i ? "," : "") + std::to_string(db);
        }
        ui::enable(eq_flat_, on);
        preset_checks();
        if (!keep) return;
        eq_text_ = all;
        keep_soon();
    }
    void keep_soon() {                                         // written once, when the dials have come to rest
        if (eq_wait_) kill_timer(eq_wait_);
        eq_wait_ = after(500, [this]() { keep_eq(); });
    }
    void keep_eq() {
        if (!eq_wait_) return;
        kill_timer(eq_wait_);
        eq_wait_ = 0;
        if (!eq_text_.empty()) save("voicekey_eq", eq_text_);
        save("voicekey_compression", std::to_string(dial_.value));
    }
    void show_time(int i) {
        if (!i) return;
        Samples s;
        int rate = 0;
        bool have = wav_read(file(i), s, rate);
        int t = have ? (int)std::lround((double)s.size() / rate) : 0;
        set_text(time_[i], have ? u::fmt("%d:%02d", t / 60, std::max(t % 60, t ? 0 : 1)) : "empty");
        color(time_[i], have ? RGB(0x20, 0x20, 0x20) : RGB(0x80, 0x80, 0x80));
    }

    // ------------------------------------------------ devices
    void fill() {
        in_ = devices(true);
        out_ = devices(false);
        auto put = [this](HWND h, const std::vector<Device>& v, const char* key, std::function<bool(const Device&)> guess) {
            Str id = setting(key), name = setting(Str(key) + "_name");
            int at = -1;
            SendMessageW(h, CB_RESETCONTENT, 0, 0);
            for (size_t i = 0; i < v.size(); i++) {
                SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)u::W(v[i].name).c_str());
                if (!id.empty() && v[i].id == id) at = (int)i;
            }
            if (at < 0 && !id.empty()) for (size_t i = 0; i < v.size(); i++) if (v[i].name == name) { at = (int)i; break; }   // in another USB socket
            if (at < 0 && !id.empty()) { SendMessageW(h, CB_ADDSTRING, 0, (LPARAM)u::W(name + " (not connected)").c_str()); at = (int)v.size(); }
            if (at < 0) for (size_t i = 0; i < v.size(); i++) if (guess(v[i])) { at = (int)i; break; }
            SendMessageW(h, CB_SETCURSEL, at, 0);   // none: it must be chosen first
        };
        put(mic_, in_, "voicekey_mic", [](const Device& d) { return !radio_like(d.name) && !u::contains(u::lower(d.name), "stereo mix"); });
        put(radio_, out_, "voicekey_radio", [](const Device& d) { return radio_like(d.name); });
        put(ear_, out_, "voicekey_listen", [](const Device& d) { return !radio_like(d.name) && u::contains(u::lower(d.name), "speaker"); });
        awake_.hold(device(mic_));
    }
    std::optional<Device> device(HWND h) const {
        auto& v = h == mic_ ? in_ : out_;
        int i = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)v.size()) return std::nullopt;
        return v[i];
    }
    void chosen(HWND h, const char* key) {
        if (auto d = device(h)) { save(key, d->id); save(Str(key) + "_name", d->name); }
        if (h == mic_) awake_.hold(device(mic_));
    }

    // ------------------------------------------------ doing it
    void begin(int message, double len, std::function<void(const std::shared_ptr<Job>&)> work, How how = MESSAGE) {
        auto j = std::make_shared<Job>();
        j->message = message;
        j->how = how;
        j->volume = SendMessageW(vol_, TBM_GETPOS, 0, 0) / 100.0;
        j->len = len;
        job_ = j;
        std::thread([j, work]() {
            try { work(j); }
            catch (std::exception& e) { j->say(e.what(), true); }
            j->act = IDLE;
            j->done = true;
        }).detach();
        tick();
    }
    bool load(int i, Samples& s, int& rate) {
        if (wav_read(file(i), s, rate)) return true;
        say(u::file_exists(file(i)) ? u::fmt("Message %d is not a sound file this window can play (WAV, 16 bits).", i) : u::fmt("Message %d is empty: record it first.", i), true);
        return false;
    }
    void play(int i) {
        if (busy()) {   // this one instead of what plays now
            if (job_->act == RECORD) { say("Stop the recording first."); return; }
            job_->stop = true;
            next_ = [this, i]() { play(i); };
            return;
        }
        Send s;
        if (!load(i, s.raw, s.rate)) return;
        if (!to_radio(s) || !radio_there(s)) return;
        const int gap = checked(repeat_) ? pause() : 0;
        s.volume = SendMessageW(vol_, TBM_GETPOS, 0, 0) / 100.0;
        begin(i, (double)s.raw.size() / s.rate, [s, gap](const std::shared_ptr<Job>& j) { if (gap) j->pause = gap; j->act = SEND; send_message(j, s); });
    }
    void listen(int i) {
        if (make_way([this, i]() { listen(i); })) return;
        if (busy()) { if (job_->act == LISTEN) { job_->stop = true; if (job_->message != i) next_ = [this, i]() { listen(i); }; } else say("Stop first."); return; }
        Samples s;
        int rate = RATE;
        if (!load(i, s, rate)) return;
        auto d = device(ear_);
        if (!d) { say("Choose the sound output to listen on first.", true); return; }
        begin(i, (double)s.size() / rate, [s, rate, d = *d](const std::shared_ptr<Job>& j) { listen_here(j, s, rate, d); });
    }
    void record(int i) {
        if (make_way([this, i]() { record(i); })) return;
        if (busy()) { if (job_->act == RECORD && job_->message == i) job_->stop = true; else say("Stop first."); return; }
        auto d = device(mic_);
        if (!d) { say("Choose the microphone first.", true); return; }
        asking_++;                                           // no VOX meanwhile
        const bool no = u::file_exists(file(i)) && !ask(this, u::fmt("Message %d has a recording already", i) + (u::trim(text(name_[i])).empty() ? "" : " (" + u::trim(text(name_[i])) + ")") + ".\n\nRecord it again? The old one is replaced when you stop.");
        asking_--;
        if (no) return;
        if (busy() || !u::make_dirs(dir())) return;
        begin(i, LONGEST / RATE, [d = *d, path = file(i), i](const std::shared_ptr<Job>& j) {
            j->act = RECORD;
            Samples s;
            int peak = 0;
            int most = 0;
            {
                Recorder r(d);
                while (!j->stop && s.size() < (size_t)LONGEST) { r.take(s, peak); j->peak = peak; most = std::max(most, peak); j->at = (double)s.size() / RATE; Sleep(30); }
                r.end(s, peak);
                most = std::max(most, loudest(s.data(), s.size()));
            }
            bool full = s.size() >= (size_t)LONGEST;
            if (full) s.resize(LONGEST);
            if (s.size() < (size_t)RATE / 2) { j->say("That was too short, so nothing was kept."); return; }
            if (!wav_write(path, s, RATE)) { j->say("The recording could not be written to " + path, true); return; }
            j->recorded = true;
            Str t = u::fmt("Message %d is recorded%s.", i, full ? ", 2 minutes: the longest there is" : "");
            if (most < 300) j->say(t + " It is nearly silent: is this the right microphone?", true);
            else if (most >= 32700) j->say(t + " It was too loud at times: speak softer or lower the microphone in Windows.", true);
            else j->say(t + " Press Listen to hear it.");
        });
    }
    void offer(int i, bool warned) {                         // after a recording. tick() raised asking_
        struct Asking { int& n; ~Asking() { n--; } } asking{asking_};
        Samples s;
        int rate = RATE;
        if (!wav_read(file(i), s, rate)) return;
        const Silence q = silence(s, rate);
        if (!q.head && !q.tail) return;
        SilenceDialog d(this, i, q, rate);
        if (d.run_modal() != 1 || g_win != this || (!d.head && !d.tail)) return;
        strip(i, d.head, d.tail, warned);
    }
    void strip(int i, bool head, bool tail, bool warned = false) {
        Samples s;
        int rate = RATE;
        if (!wav_read(file(i), s, rate)) return;
        const Silence q = silence(s, rate);
        if (tail) strip_end(s, q);
        if (head) strip_beginning(s, q);
        if (!wav_write(file(i), s, rate)) { say("The recording could not be written to " + file(i), true); return; }
        show_time(i);
        if (warned) return;                                   // what is wrong with the recording matters more
        const Str a = head && q.head ? seconds(q.head, rate) + " at the beginning" : "", b = tail && q.tail ? seconds(q.tail, rate) + " at the end" : "";
        say(u::fmt("Message %d: removed ", i) + a + (!a.empty() && !b.empty() ? " and " : "") + b + ". Press Listen to hear it.");
    }
    void strip_asked(int i, bool head) {                      // from the menu
        if (make_way([this, i, head]() { strip_asked(i, head); })) return;
        if (busy()) { say("Stop first."); return; }
        Samples s;
        int rate = RATE;
        if (!wav_read(file(i), s, rate)) { say(u::file_exists(file(i)) ? u::fmt("Message %d is not a sound file this window can change (WAV, 16 bits).", i) : u::fmt("Message %d is empty.", i), true); return; }
        const Silence q = silence(s, rate);
        const size_t n = head ? q.head : q.tail;
        const Str where = head ? "at the beginning" : "at the end";
        if (!n) { say(u::fmt("Message %d has no silence ", i) + where + "."); return; }
        asking_++;
        const bool yes = ask(this, u::fmt("Message %d has ", i) + seconds(n, rate) + " of silence " + where + ".\n\nRemove it? This cannot be undone.");
        if (g_win != this) return;
        asking_--;
        if (yes && !busy()) strip(i, head, !head);
    }
    void remove(int i) {
        if (make_way([this, i]() { remove(i); })) return;
        struct Asking { int& n; explicit Asking(int& x) : n(x) { n++; } ~Asking() { n--; } } asking(asking_);
        if (busy()) { say("Stop first."); return; }
        if (!u::file_exists(file(i))) { say(u::fmt("Message %d is empty already.", i)); return; }
        if (!ask(this, u::fmt("Delete the recording of message %d?\n\nThis cannot be undone.", i))) return;
        u::remove_file(file(i));
        show_time(i);
        say(u::fmt("Message %d is deleted.", i));
    }
    void tick() {
        auto mic = device(mic_);
        mic_level_.open(mic ? mic->id : "");
        if (u::mono_seconds() - level_read_ > 0.5) { level_read_ = u::mono_seconds(); show_level(); }
        if (held_ && !still_held()) talk(false);
        bool b = busy();
        if (b) state_.redraw();
        if (job_ && job_->done) {
            auto j = job_;
            job_ = nullptr;
            { std::lock_guard<std::mutex> g(j->mx); say(j->text, j->bad); }
            if (j->how > HOLD && j->bad) { vox_ = 0; vox_checks(); }
            show_time(j->message);
            b = false;
            if (j->recorded) { asking_++; after(1, [this, j]() { offer(j->message, j->bad); }); }
        }
        if (b != was_busy_) {
            was_busy_ = b;
            for (HWND h : {mic_, radio_, ear_}) ui::enable(h, !b);
            ui::enable(vol_, !b || job_->how != MESSAGE);
            meter_.redraw();
            ui::enable(stop_, b);
            state_.redraw();
        }
        if (b || job_ == nullptr) for (int i = 1; i <= MESSAGES; i++) {
            Str t = b && job_->act == RECORD && job_->message == i ? "Stop" : "Record";
            if (text(rec_[i]) != t) set_text(rec_[i], t);
        }
        if (!b && next_) { auto f = next_; next_ = nullptr; f(); }
        else if (!b && vox_ && (!wrong_ || u::mono_seconds() - said_ > 3) && !asking_ && !held_) go_vox();
    }
    void draw(Graphics& g, int w, int h) {
        int act = busy() ? job_->act.load() : IDLE;
        Color back = act == SEND || act == LIVE ? Color(255, 0xa0, 0x18, 0x18) : act == RECORD ? Color(255, 0x7a, 0x4a, 0x00) : act == PAUSE || act == WAIT || act == STREAMS ? Color(255, 0x1c, 0x5a, 0x34) : act == LISTEN ? Color(255, 0x1c, 0x44, 0x70) : Color(255, 0x30, 0x38, 0x40);
        g.Clear(back);
        Font f(L"Segoe UI", (REAL)S(act == IDLE ? 13 : 15), act == IDLE ? FontStyleRegular : FontStyleBold, UnitPixel);
        Str t = line_;
        double part = 0;
        if (act != IDLE) {
            double at = job_->at, len = job_->len;
            Str n = job_->message ? u::trim(text(name_[job_->message])) : "";
            Str m = u::fmt("message %d", job_->message) + (n.empty() ? "" : ", " + n);
            auto clock = [](double s) { int x = (int)s; return u::fmt("%d:%02d", x / 60, x % 60); };
            { std::lock_guard<std::mutex> l(job_->mx); t = job_->bad ? job_->text : ""; }
            if (!t.empty()) {}
            else if (act == SEND) t = "ON THE AIR: " + m + "   " + clock(at) + " of " + clock(len + 0.5) + (job_->pause ? u::fmt("   (%d)", job_->count.load()) : "");
            else if (act == LIVE) t = "ON THE AIR: your microphone   " + clock(at) + (job_->how == HOLD ? "   Let go of F11 to receive" : "   VOX");
            else if (act == WAIT) t = "VOX is on: speak to transmit. Esc turns it off.";
            else if (act == STREAMS) t = "Your microphone goes to the radio. The radio's VOX decides. Esc ends it.";
            else if (act == PAUSE) t = u::fmt("Listening. Again in %d s: ", std::max(1, (int)std::ceil(len - at))) + m;
            else if (act == RECORD) t = "Recording " + m + "   " + clock(at) + " of 2:00";
            else t = "Listening here to " + m + "   " + clock(at) + " of " + clock(len + 0.5);
            part = act == RECORD ? std::min(1.0, std::sqrt(job_->peak / 32768.0)) : len > 0 ? std::min(1.0, at / len) : 0;
        }
        SolidBrush ink(wrong_ && act == IDLE ? Color(255, 0xff, 0xc0, 0x90) : Color(255, 255, 255, 255));
        StringFormat sf;
        sf.SetLineAlignment(StringAlignmentCenter);
        sf.SetTrimming(StringTrimmingEllipsisCharacter);
        std::wstring s = u::W(t);
        g.DrawString(s.c_str(), -1, &f, RectF((REAL)S(8), 0, (REAL)w - S(14), (REAL)h - S(act == IDLE ? 0 : 8)), &sf, &ink);
        if (act != IDLE) {
            SolidBrush dim(Color(90, 255, 255, 255)), full(act == RECORD && job_->peak >= 32000 ? Color(255, 0xff, 0x60, 0x40) : Color(255, 0xff, 0xe0, 0x80));
            g.FillRectangle(&dim, 0, h - S(8), w, S(8));
            g.FillRectangle(&full, RectF(0, (REAL)h - S(8), (REAL)(w * part), (REAL)S(8)));
        }
    }
};
}  // namespace

// While Voice Key or the CW Keyer is open, F1 to F12 are its keys in every window of OpenLogBook, and what they usually do needs Shift.
static bool keyer_keys(App* app, MSG& m) {
    if (m.message == WM_KEYUP && m.wParam == VK_F11) { keyer->talk(false); return false; }
    const HWND root = GetAncestor(m.hwnd, GA_ROOT), above = GetWindow(root, GW_OWNER);
    if (!IsWindowEnabled(app->hwnd) || (above && !IsWindowEnabled(above))) return false;   // a dialog waits for an answer
    const bool foreign = !Window::from(root);   // a contest's window
    if (m.message == WM_CHAR && foreign && m.wParam > ' ') { keyer->typed(); return false; }
    if (m.message == WM_SYSKEYUP && m.wParam == VK_F10 && GetKeyState(VK_SHIFT) >= 0) return true;
    if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return false;
    if (m.wParam == VK_ESCAPE && foreign && keyer->sending()) { keyer->stop_now(); return true; }
    if (m.wParam < VK_F1 || m.wParam > VK_F12 || GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_MENU) < 0) return false;
    if (m.lParam & (1 << 30)) return true;      // held down
    const int n = (int)m.wParam - VK_F1 + 1;
    if (GetKeyState(VK_CONTROL) < 0) { if (n <= MESSAGES) keyer->press_listen(n); }
    else if (n <= MESSAGES) keyer->press(n);
    else if (n == 11) keyer->talk(true);
    else if (n == 12) keyer->toggle_repeat();
    return true;
}
void open_voice_key(App* app) {
    if (g_win) { ShowWindow(g_win->hwnd, SW_RESTORE); SetForegroundWindow(g_win->hwnd); return; }
    if (app->rig_left_alone()) { info(app, "An external program has the radio. Turn off Tools > External Logging to use Voice Key."); return; }
    if (keyer) keyer->leave();
    keyer_opens(app, new VoiceKey(app));
}
Keyer* keyer = nullptr;
void keyer_opens(App* app, Keyer* k) {
    keyer = k;
    app->voice_keys(true);
    first_look = [app](MSG& m) { return keyer && keyer_keys(app, m); };
}
void keyer_closed(App* app, Keyer* k) { if (keyer == k) { keyer = nullptr; app->voice_keys(false); } }
void close_keyer() { if (keyer) keyer->leave(); }
void keyer_receive() { if (keyer) keyer->receive(); }
void keyer_typed() { if (keyer) keyer->typed(); }
bool keyer_stop() { if (!keyer || !keyer->sending()) return false; keyer->stop_now(); return true; }
bool keyer_sending() { return keyer && keyer->sending(); }
Str voice_key_mode(const Str& mode) {   // the mode without the data mode Voice Key uses while it plays
    if (u::mono_seconds() > g_data) return mode;
    for (const char* e : {"-D", "-DATA"}) if (u::ends(mode, e)) return mode.substr(0, mode.size() - strlen(e));
    if (u::contains(mode, "PKT") || u::contains(mode, "DATA") || u::contains(mode, "DIG")) return u::contains(mode, "L") ? "LSB" : "USB";
    return mode;
}
