// Voice Key: ten messages recorded from a microphone of this computer and played over the radio through its sound input.
// One thread does one thing at a time (record, listen, transmit); the window shows what it does. The recordings are ordinary
// WAV files in the data folder.
#include "app.h"
#include "paintbox.h"
#include "rigctl.h"
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <algorithm>
#include <cmath>

using namespace ui;
using namespace Gdiplus;

namespace {
const int MESSAGES = 10, RATE = 16000, LONGEST = 120 * RATE;
double repeat_limit() {   // seconds; a test may ask for less, never for more
    const char* e = getenv("HAMLOG_VOICE_LIMIT_SECONDS");
    double v = e ? atof(e) : 0;
    return v > 0 && v < 600 ? v : 600;
}
// Tests: files in this folder instead of sound devices. mic.wav is what the microphone hears; what is played is written to play_N.wav.
Str test_dir() { return u::env("HAMLOG_VOICE_TEST"); }

// ---------------------------------------------------------------- sound files
typedef std::vector<int16_t> Samples;
Str wav_bytes(const Samples& s, int rate) {
    Str o = "RIFF";
    auto n = [&](uint32_t v, int b) { for (int i = 0; i < b; i++) o += (char)(v >> (8 * i)); };
    uint32_t size = (uint32_t)(s.size() * 2);
    n(36 + size, 4); o += "WAVEfmt "; n(16, 4); n(1, 2); n(1, 2); n(rate, 4); n(rate * 2, 4); n(2, 2); n(16, 2); o += "data"; n(size, 4);
    o.append((const char*)s.data(), size);
    return o;
}
bool wav_read(const Str& path, Samples& out, int& rate) {   // 16 bits, mono or stereo: also files from another program
    Str d;
    if (!u::read_file(path, d) || d.size() < 44 || d.compare(0, 4, "RIFF") || d.compare(8, 4, "WAVE")) return false;
    auto n = [&](size_t at, int b) { uint32_t v = 0; for (int i = 0; i < b && at + i < d.size(); i++) v |= (uint32_t)(uint8_t)d[at + i] << (8 * i); return v; };
    int channels = 0;
    for (size_t at = 12; at + 8 <= d.size();) {
        size_t size = n(at + 4, 4), body = at + 8;
        if (!d.compare(at, 4, "fmt ")) {
            uint32_t tag = n(body, 2);
            channels = (int)n(body + 2, 2);
            rate = (int)n(body + 4, 4);
            if ((tag != 1 && tag != 0xFFFE) || n(body + 14, 2) != 16 || channels < 1 || channels > 2 || rate < 8000 || rate > 96000) return false;
        } else if (!d.compare(at, 4, "data")) {
            if (!channels) return false;
            size = std::min(size, d.size() - body);
            size_t frames = std::min(size / (2 * channels), (size_t)120 * rate);
            out.resize(frames);
            const auto* p = (const uint8_t*)d.data() + body;
            for (size_t i = 0; i < frames; i++) {
                int v = 0;
                for (int c = 0; c < channels; c++, p += 2) v += (int16_t)(p[0] | p[1] << 8);
                out[i] = (int16_t)(v / channels);
            }
            return !out.empty();
        }
        at = body + size + (size & 1);
    }
    return false;
}

// ---------------------------------------------------------------- sound devices
struct Device { Str id, name; UINT number = 0; };
std::map<Str, Str> endpoint_names() {   // the whole names: the older interface cuts them at 31 letters
    std::map<Str, Str> out;
    IMMDeviceEnumerator* e = nullptr;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator), (void**)&e))) return out;
    IMMDeviceCollection* c = nullptr;
    if (SUCCEEDED(e->EnumAudioEndpoints(eAll, DEVICE_STATE_ACTIVE, &c))) {
        UINT n = 0;
        c->GetCount(&n);
        for (UINT i = 0; i < n; i++) {
            IMMDevice* d = nullptr;
            if (FAILED(c->Item(i, &d))) continue;
            LPWSTR id = nullptr;
            IPropertyStore* p = nullptr;
            static const PROPERTYKEY NAME = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
            if (SUCCEEDED(d->GetId(&id)) && SUCCEEDED(d->OpenPropertyStore(STGM_READ, &p))) {
                PROPVARIANT v;
                PropVariantInit(&v);
                if (SUCCEEDED(p->GetValue(NAME, &v)) && v.vt == VT_LPWSTR) out[u::N(id)] = u::N(v.pwszVal);
                PropVariantClear(&v);
            }
            if (p) p->Release();
            if (id) CoTaskMemFree(id);
            d->Release();
        }
        c->Release();
    }
    e->Release();
    return out;
}
std::vector<Device> devices(bool input) {
    std::vector<Device> out;
    if (!test_dir().empty()) {
        if (input) out.push_back({"test-mic", "Test microphone", 0});
        else { out.push_back({"test-radio", "Test USB Audio CODEC", 0}); out.push_back({"test-speakers", "Test speakers", 1}); }
        return out;
    }
    auto names = endpoint_names();
    UINT n = input ? waveInGetNumDevs() : waveOutGetNumDevs();
    for (UINT i = 0; i < n; i++) {
        Device d;
        d.number = i;
        size_t size = 0;
        const UINT ASK_SIZE = 0x0812, ASK = 0x0811;   // DRV_QUERYFUNCTIONINSTANCEIDSIZE, DRV_QUERYFUNCTIONINSTANCEID
        auto send = [&](UINT m, DWORD_PTR a, DWORD_PTR b) { return input ? waveInMessage((HWAVEIN)(UINT_PTR)i, m, a, b) : waveOutMessage((HWAVEOUT)(UINT_PTR)i, m, a, b); };
        if (!send(ASK_SIZE, (DWORD_PTR)&size, 0) && size > 2 && size < 2000) {
            std::wstring w(size / sizeof(wchar_t) + 1, 0);
            if (!send(ASK, (DWORD_PTR)&w[0], size)) d.id = u::N(w.c_str());
        }
        auto it = names.find(d.id);
        if (it != names.end()) d.name = it->second;
        else if (input) { WAVEINCAPSW c{}; if (waveInGetDevCapsW(i, &c, sizeof c)) continue; d.name = u::N(c.szPname); }
        else { WAVEOUTCAPSW c{}; if (waveOutGetDevCapsW(i, &c, sizeof c)) continue; d.name = u::N(c.szPname); }
        if (d.id.empty()) d.id = d.name;
        out.push_back(d);
    }
    return out;
}
bool radio_like(const Str& n) {   // the sound device of a radio or an interface, as far as its name tells
    Str l = u::lower(n);
    return u::contains(l, "usb audio codec") || u::contains(l, "usb audio device") || u::contains(l, "digirig") || u::contains(l, "signalink");
}
struct SoundError : std::runtime_error { using std::runtime_error::runtime_error; };
WAVEFORMATEX format(int rate) {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = rate; f.wBitsPerSample = 16; f.nBlockAlign = 2; f.nAvgBytesPerSec = rate * 2;
    return f;
}
Str sound_reason(MMRESULT r) {
    if (r == MMSYSERR_ALLOCATED) return "another program has it";
    if (r == MMSYSERR_BADDEVICEID || r == MMSYSERR_NODRIVER) return "it is not connected";
    return u::fmt("Windows sound error %u", r);
}
int loudest(const int16_t* p, size_t n) { int m = 0; for (size_t i = 0; i < n; i++) m = std::max(m, std::abs((int)p[i])); return m; }
// Takes the silence off both ends of a recording. The room's own noise counts as silence, and so does the click of the mouse button.
void trim(Samples& s, int rate) {
    const size_t step = rate / 50, n = s.size() / step;       // 20 ms
    if (n < 25) return;
    std::vector<int> peak(n);
    for (size_t i = 0; i < n; i++) peak[i] = loudest(&s[i * step], step);
    std::vector<int> sorted = peak;
    std::sort(sorted.begin(), sorted.end());
    const int top = sorted[n - 1 - n / 50], noise = sorted[n / 20];
    if (top < 300) return;
    const double limit = std::min(std::max(top * 0.04, noise * 2.0), top * 0.25);
    auto sound = [&](size_t i) { return i + 3 <= n && peak[i] > limit && peak[i + 1] > limit && peak[i + 2] > limit; };   // 60 ms on end
    size_t a = 0, b = n;
    while (a < n && !sound(a)) a++;
    if (a == n) return;
    while (b > a + 3 && !sound(b - 3)) b--;
    a = a > 10 ? a - 10 : 0;                                  // 0.2 s before, for a soft first letter, 0.3 s after
    b = std::min(n, b + 15);
    s = Samples(s.begin() + a * step, b == n ? s.end() : s.begin() + b * step);
}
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

float& test_level() { static float v = 1; return v; }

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

class Player {   // one recording to one output
public:
    Player(const Device& d, const Samples& s, int rate) : s_(s), rate_(rate), test_(test_dir()) {
        if (!test_.empty()) { static std::atomic<int> count{0}; file_ = u::path_join(test_, u::fmt("play_%d_%s.wav", ++count, d.id.c_str())); return; }
        auto f = format(rate);
        if (auto r = waveOutOpen(&h_, d.number, &f, 0, 0, CALLBACK_NULL)) throw SoundError(d.name + " could not be opened: " + sound_reason(r));
        hdr_.lpData = (LPSTR)s_.data();
        hdr_.dwBufferLength = (DWORD)(s_.size() * 2);
        if (auto r = waveOutPrepareHeader(h_, &hdr_, sizeof hdr_)) { waveOutClose(h_); throw SoundError(d.name + ": " + sound_reason(r)); }
    }
    ~Player() {
        if (!test_.empty()) {
            Samples x(s_.begin(), s_.begin() + (began_ ? std::min(s_.size(), (size_t)at()) : 0));
            u::write_file(file_, wav_bytes(x, rate_));
            return;
        }
        waveOutReset(h_);
        waveOutUnprepareHeader(h_, &hdr_, sizeof hdr_);
        waveOutClose(h_);
    }
    void start() {
        began_ = moved_ = u::mono_seconds();
        if (test_.empty()) if (auto r = waveOutWrite(h_, &hdr_, sizeof hdr_)) throw SoundError("The sound could not be played: " + sound_reason(r));
    }
    bool done() {   // throws when the device went away
        if (!test_.empty()) return at() >= (long long)s_.size();
        if (hdr_.dwFlags & WHDR_DONE) {
            if (u::mono_seconds() - began_ < (double)s_.size() / rate_ * 0.8 - 0.5) throw SoundError("The sound output stopped: was it unplugged?");
            return true;
        }
        long long a = at();
        double now = u::mono_seconds();
        if (a != last_) { last_ = a; moved_ = now; }
        if (now - moved_ > 2) throw SoundError("The sound output does not move: was it unplugged?");
        return false;
    }
    long long at() {   // samples played
        if (!test_.empty()) return (long long)((u::mono_seconds() - began_) * rate_);
        MMTIME t{};
        t.wType = TIME_SAMPLES;
        if (waveOutGetPosition(h_, &t, sizeof t)) return last_;
        return t.wType == TIME_SAMPLES ? (long long)t.u.sample : t.wType == TIME_BYTES ? (long long)t.u.cb / 2 : last_;
    }
private:
    Samples s_;
    int rate_;
    Str test_, file_;
    HWAVEOUT h_ = nullptr;
    WAVEHDR hdr_{};
    double began_ = 0, moved_ = 0;
    long long last_ = 0;
};
class Recorder {
public:
    explicit Recorder(const Device& d) {
        if (!test_dir().empty()) { int r; if (!wav_read(u::path_join(test_dir(), "mic.wav"), mic_, r)) throw SoundError("no mic.wav"); began_ = u::mono_seconds(); return; }
        auto f = format(RATE);
        if (auto r = waveInOpen(&h_, d.number, &f, 0, 0, CALLBACK_NULL)) throw SoundError(d.name + " could not be opened: " + sound_reason(r) + ".\n\nIf the microphone is there, look in Windows Settings > Privacy & security > Microphone whether desktop apps may use it");
        for (int i = 0; i < 8; i++) {
            buf_[i].resize(RATE / 10);
            hdr_[i] = WAVEHDR{};
            hdr_[i].lpData = (LPSTR)buf_[i].data();
            hdr_[i].dwBufferLength = (DWORD)(buf_[i].size() * 2);
            waveInPrepareHeader(h_, &hdr_[i], sizeof(WAVEHDR));
            waveInAddBuffer(h_, &hdr_[i], sizeof(WAVEHDR));
        }
        if (auto r = waveInStart(h_)) { close(); throw SoundError(d.name + ": " + sound_reason(r)); }
        heard_ = u::mono_seconds();
    }
    ~Recorder() { close(); }
    void take(Samples& out, int& peak) {   // what came in since the last time
        if (!h_) {
            size_t upto = (size_t)((u::mono_seconds() - began_) * RATE);
            size_t from = out.size();
            for (; given_ < upto; given_++) out.push_back((int16_t)(mic_[given_ % mic_.size()] * test_level()));
            if (out.size() > from) peak = loudest(&out[from], out.size() - from);
            return;
        }
        while (hdr_[next_].dwFlags & WHDR_DONE) {
            auto& h = hdr_[next_];
            auto* p = (const int16_t*)h.lpData;
            size_t n = h.dwBytesRecorded / 2;
            out.insert(out.end(), p, p + n);
            if (n) { peak = loudest(p, n); heard_ = u::mono_seconds(); }
            h.dwFlags &= ~(DWORD)WHDR_DONE;
            if (!ended_) if (auto r = waveInAddBuffer(h_, &h, sizeof h)) throw SoundError("The microphone stopped: " + sound_reason(r));
            next_ = (next_ + 1) % 8;
            if (ended_ && ++last_ >= 8) return;
        }
        if (!ended_ && u::mono_seconds() - heard_ > 3) throw SoundError("No sound comes from the microphone: was it unplugged?");
    }
    void end(Samples& out, int& peak) { if (h_ && !ended_) { ended_ = true; waveInReset(h_); } take(out, peak); }
private:
    void close() {
        if (!h_) return;
        waveInReset(h_);
        for (auto& h : hdr_) waveInUnprepareHeader(h_, &h, sizeof h);
        waveInClose(h_);
        h_ = nullptr;
    }
    HWAVEIN h_ = nullptr;
    WAVEHDR hdr_[8];
    Samples buf_[8], mic_;
    size_t given_ = 0;
    int next_ = 0, last_ = 0;
    bool ended_ = false;
    double heard_ = 0, began_ = 0;
};

// ---------------------------------------------------------------- the thread
enum Act { IDLE, RECORD, LISTEN, SEND, PAUSE };
struct Job {
    std::atomic<int> act{IDLE}, peak{0};
    std::atomic<int> pause{0};                                 // seconds between playbacks, 0: once. May change while it plays
    std::atomic<bool> stop{false}, last{false}, done{false};   // last: this playback ends, and no other follows
    std::atomic<double> at{0}, len{0};                         // seconds
    std::atomic<int> count{0};                                 // playbacks begun
    int message = 0;
    std::mutex mx;
    Str text;                                                  // how it ended, or what is wrong
    bool bad = false;
    void say(const Str& s, bool wrong = false) { std::lock_guard<std::mutex> g(mx); text = s; bad = wrong; }
};
struct Send {
    std::shared_ptr<RigCommands> cmds;                         // none: no radio is set up, it transmits by VOX
    std::function<std::shared_ptr<Rig>()> get;
    Samples sound;
    int rate = RATE;
    Device out;
};
int level_at(const Samples& s, long long at, int rate) {       // the loudest of what plays now
    long long a = std::max(0LL, at - rate / 40), b = std::min((long long)s.size(), at + rate / 40);
    return a < b ? loudest(&s[a], (size_t)(b - a)) : 0;
}
std::atomic<double> g_data{0};                                 // until then a data mode of the radio is only ours

double rig_mhz(const RigCommands& c, Rig& r) {
    if (c.kind == "icom") {
        Str a = r.raw("\x03");
        if (a.size() < 6) throw CatError("No answer from the radio");
        return bcd_to_int((const uint8_t*)a.data() + 1, a.size() - 1) / 1e6;
    }
    return r.read().mhz;
}
bool rig_sends(const RigCommands& c, Rig& r) {
    if (c.kind == "icom") { Str t = r.raw(Str("\x1C\0", 2)); return t.size() >= 3 && t[2]; }
    if (c.kind == "flrig") return u::trim(r.raw("rig.get_ptt")) == "1";
    if (c.kind == "rigctld") return u::trim(r.raw("t")) == "1";
    try {
        if (c.kind == "kenwood") { Str t = r.raw("IF;"); return t.size() > 30 && t[28] == '1'; }
        if (c.kind == "yaesu") { Str t = r.raw("TX;"); return t.size() >= 4 && t[2] != '0'; }
    } catch (CatError& e) { if (u::contains(e.what(), "refused")) return false; throw; }   // it cannot tell
    auto q = r.read();
    return q.meters.has_tx && q.meters.tx;
}

void send_message(const std::shared_ptr<Job>& j, const Send& s) {
    const RigCommands* c = s.cmds.get();
    bool keyed = false, switched = false, broke = false;
    Str mode;
    int filter = 0;
    double mhz = 0;
    // back to receive and to the mode it was in: again and again until the radio answers
    auto restore = [&]() {
        const double t0 = u::mono_seconds();
        while ((keyed || switched) && u::mono_seconds() - t0 < 90) {
            try {
                if (auto r = s.get()) {
                    if (keyed) { c->send_sound(*r, false); keyed = false; }
                    if (switched) { c->computer_sound(*r, mode, filter, false); switched = false; }
                    break;
                }
            } catch (std::exception&) {}
            broke = true;
            if (keyed) { j->last = true; j->say("The connection to the radio broke. Look at the radio: stop it there if it still transmits.", true); }
            Sleep(200);
        }
        if (g_data > 0) g_data = u::mono_seconds() + 3;   // what the main window still reads late
        if (broke && !keyed) j->say("The connection to the radio broke while sending. It is back, and the radio receives again.", true);
        if (keyed) j->say("The radio did not answer any more. Make sure that it does not transmit.", true);
    };
    try {
        if (c) {
            auto r = s.get();
            if (!r) throw SoundError("The radio is not connected.");
            if (rig_sends(*c, *r)) throw SoundError("The radio is transmitting already.");
            std::tie(mode, filter) = c->get_mode(*r);
            if (!c->voice_mode(mode)) throw SoundError("The radio is in " + mode + ". Choose SSB, AM or FM first.");
            mhz = rig_mhz(*c, *r);
            const bool data = c->needs_data(mode) || u::ends(mode, "-D");
            const Str in = c->sound_input(*r, data);
            const bool usb = u::contains(in, "USB") || u::contains(in, "M/U") || u::contains(in, "MUA");
            if (in == "MIC" || in == "LAN" || in == "WLAN" || (!in.empty() && !usb && radio_like(s.out.name)))
                throw SoundError("Not sent: the radio takes its sound from " + in + ". In Rig Control > Settings, set \"" + c->sound_item(data) + "\" to USB.");
        }
        const double began = u::mono_seconds();
        for (;;) {
            j->act = SEND;
            j->at = 0;
            Str why;
            {
                Player p(s.out, s.sound, s.rate);   // first, so that nothing transmits when the sound does not work
                if (j->stop) break;
                double air = 0;
                if (c) {
                    auto r = s.get();
                    if (!r) throw SoundError("The radio is not connected.");
                    if (c->needs_data(mode)) { g_data = 1e18; switched = true; c->computer_sound(*r, mode, filter, true); }
                    if (j->stop) { restore(); break; }
                    keyed = true;
                    c->send_sound(*r, true);
                    for (int i = 0; i < 10 && !j->stop; i++) Sleep(20);   // relays
                }
                j->count++;
                p.start();
                double asked = u::mono_seconds();
                while (!j->stop && !p.done()) {
                    j->at = (double)p.at() / s.rate;
                    j->peak = level_at(s.sound, p.at(), s.rate);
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
            restore();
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
            j->len = (double)s.sound.size() / s.rate;
        }
    } catch (std::exception& e) { j->say(e.what(), true); }
    restore();
}

// ---------------------------------------------------------------- the window
class VoiceKey;
VoiceKey* g_win = nullptr;

class VoiceKey : public Window {
public:
    explicit VoiceKey(App* app) : app_(app) {
        g_win = this;
        create("Voice Key", 760, 620, nullptr, true, false, 660, 600);
        root.margin = S(10);
        root.vgap = S(5);
        root.col_weight(0, 1);

        Grid* d = root.add_grid(0, 0, EW);
        d->hgap = S(8);
        d->vgap = S(4);
        d->col_weight(1, 1);
        int row = 0;
        auto pick = [&](const Str& t, HWND& h, const char* key) {
            d->add(label(t), row, 0, text_w("Volume to the radio") + S(6), line_h(), W_);
            h = combo({}, false, "", [this, &h, key]() { chosen(h, key); });
            d->add(h, row++, 1, S(400), edit_h(), EW);
        };
        pick("Microphone", mic_, "voicekey_mic");
        auto slide = [&](const Str& t, HWND& h, HWND& l, int at) {
            d->add(label(t), row, 0, text_w("Volume to the radio") + S(6), line_h(), W_);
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
        slide("Recording level", lev_, lev_lbl_, 0);
        pick("To the radio", radio_, "voicekey_radio");
        slide("Volume to the radio", vol_, vol_lbl_, (int)std::clamp<long long>(u::to_int(setting("voicekey_volume")).value_or(50), 0, 100));
        pick("Listen on", ear_, "voicekey_listen");
        meter_.create(this);
        meter_.paint = [this](Graphics& gr, int w, int h) { draw_meter(gr, w, h); };
        d->add(meter_.hwnd, 0, 2, S(236), S(130), NSEW, 1, 5, {S(6), 0, 0, 0});

        Grid* o = root.add_grid(1, 0, EW);
        o->hgap = S(8);
        o->col_weight(3, 1);
        repeat_ = check("Repeat (F12)", setting("voicekey_repeat") == "1", [this]() { save("voicekey_repeat", checked(repeat_) ? "1" : "0"); pause_now(); });
        o->add(repeat_, 0, 0, text_w("Repeat (F12)") + S(26), edit_h(), W_);
        o->add(label("Pause"), 0, 1, text_w("Pause"), line_h(), W_);
        Str p = setting("voicekey_pause");
        pause_ = combo({"3 seconds", "5 seconds", "10 seconds"}, false, (p == "3" || p == "10" ? p : Str("5")) + " seconds", [this]() { save("voicekey_pause", std::to_string(pause())); pause_now(); });
        o->add(pause_, 0, 2, edit_w(12), edit_h(), W_);
        const Str hint = "F1 to F10: over the radio     Ctrl+F1 to F10: listen here";
        o->add(label(hint, f_small), 0, 3, text_w(hint, f_small) + S(6), line_h(), E_);
        volume_moved(false);

        Grid* g = root.add_grid(2, 0, NSEW);
        g->hgap = S(8);
        g->vgap = S(4);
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
        b->add(state_.hwnd, 0, 0, S(400), S(46), EW);
        stop_ = button("Stop (Esc)", [this]() { stop_now(); }, true);
        b->add(stop_, 0, 1, button_w("Stop (Esc)") + S(20), S(46), W_);

        HMENU bar = CreateMenu(), m = CreatePopupMenu(), del = CreatePopupMenu();
        for (int i = 1; i <= MESSAGES; i++) { AppendMenuW(del, MF_STRING, 400 + i, u::W(u::fmt("Message %d...", i)).c_str()); on_menu(400 + i, [this, i]() { remove(i); }); }
        AppendMenuW(m, MF_POPUP, (UINT_PTR)del, L"Delete a recording");
        AppendMenuW(m, MF_STRING, 420, L"Look for sound devices again");
        AppendMenuW(m, MF_STRING, 421, L"Open the folder with the recordings");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 422, L"Close");
        on_menu(420, [this]() { fill(); say("The lists of sound devices are up to date."); });
        on_menu(421, []() { u::make_dirs(dir()); u::open_shell(dir()); });
        on_menu(422, [this]() { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"Recordings");
        SetMenu(hwnd, bar);

        fill();
        for (int i = 1; i <= MESSAGES; i++) show_time(i);
        say("Press Record beside a message to record it, and Play to send it over the radio.");
        on_close = [this]() { finish(); return true; };
        on_destroy = [this]() { finish(); if (g_win == this) { g_win = nullptr; app_->voice_keys(false); } };
        destroy_later();
        show();
        set_timer(80, [this]() { tick(); });
        set_timer(40, [this]() { swing(); });
        tick();
        app_->voice_keys(true);
    }
    void finish() {
        for (int i = 1; i <= MESSAGES && IsWindow(name_[1]); i++) keep_name(i);
        next_ = nullptr;
        halt(8);
    }
    void halt(double secs) {   // everything stops; back when the radio receives again, or after so long
        if (!job_) return;
        job_->stop = true;
        double t = u::mono_seconds();
        while (!job_->done && u::mono_seconds() - t < secs) Sleep(10);
    }
    bool busy() const { return job_ && !job_->done; }
    bool sending() const { return busy() && (job_->act == SEND || job_->act == PAUSE); }
    void typed() { if (sending() && job_->pause) job_->last = true; }
    void press(int i) {   // F1 to F10: the same key again stops it
        if (sending() && job_->message == i && !job_->stop) stop_now();
        else play(i);
    }
    void press_listen(int i) { listen(i); }
    void toggle_repeat() {
        SendMessageW(repeat_, BM_SETCHECK, checked(repeat_) ? BST_UNCHECKED : BST_CHECKED, 0);
        save("voicekey_repeat", checked(repeat_) ? "1" : "0");
        pause_now();
        if (!busy()) say(checked(repeat_) ? "Repeat is on." : "Repeat is off.");
    }
    void stop_now() {
        next_ = nullptr;
        if (busy()) job_->stop = true;
        else say("Nothing is playing.");
    }
    bool pre_translate(MSG& m) override {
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
        if (msg == WM_DEVICECHANGE && !busy() && mic_) { if (refill_) kill_timer(refill_); refill_ = after(800, [this]() { refill_ = 0; if (!busy()) fill(); }); }
        return Window::handle(msg, wp, lp);
    }

private:
    App* app_;
    HWND mic_ = nullptr, radio_ = nullptr, ear_ = nullptr, repeat_ = nullptr, pause_ = nullptr, vol_ = nullptr, vol_lbl_ = nullptr, lev_ = nullptr, lev_lbl_ = nullptr, stop_ = nullptr;
    HWND play_[MESSAGES + 1]{}, name_[MESSAGES + 1]{}, time_[MESSAGES + 1]{}, rec_[MESSAGES + 1]{}, hear_[MESSAGES + 1]{};
    PaintBox state_, meter_;
    MicLevel mic_level_;
    double over_ = 0, level_read_ = 0;
    int shown_ = -1;                                // what the meter says it shows
    double needle_ = 0;                             // 0 to 1 over the scale
    std::vector<Device> in_, out_;
    std::shared_ptr<Job> job_;
    std::function<void()> next_;                    // to do when the present thing has stopped
    bool wrong_ = false, was_busy_ = true;
    int refill_ = 0;
    Str line_;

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
        const PointF hub(w / 2.0f, 30 * s + r);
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
        const Str t = act == SEND ? "To the radio" : act == LISTEN ? "Listening" : act == RECORD ? "Recording" : "Level";
        g.DrawString(u::W(t).c_str(), -1, &name, RectF(0, h * 0.60f, (REAL)w, 18 * s), &mid, &ink);
        g.DrawString(L"dB", -1, &small, RectF(0, h * 0.60f + 15 * s, (REAL)w, 14 * s), &mid, &ink);
        Pen shade(Color(60, 0, 0, 0), 2.5f * s), hand(Color(255, 0x18, 0x18, 0x18), 2 * s);
        PointF tip = at(needle_, r + 3 * s), foot = at(needle_, 10 * s);
        g.DrawLine(&shade, PointF(foot.X + 2 * s, foot.Y + 2 * s), PointF(tip.X + 2 * s, tip.Y + 2 * s));
        g.DrawLine(&hand, foot, tip);
        const bool over = u::mono_seconds() < over_;
        SolidBrush lamp(over ? Color(255, 0xff, 0x20, 0x10) : Color(255, 0x8a, 0x50, 0x48));
        g.FillEllipse(&lamp, RectF(w - 24 * s, h - 24 * s, 11 * s, 11 * s));
        g.DrawString(L"PEAK", -1, &small, RectF(w - 64 * s, h - 26 * s, 40 * s, 15 * s), &mid, &ink);
        g.ResetClip();
    }
    void say(const Str& s, bool wrong = false) { line_ = s; wrong_ = wrong; state_.redraw(); }
    void volume_moved(bool keep) {
        int v = (int)SendMessageW(vol_, TBM_GETPOS, 0, 0);
        set_text(vol_lbl_, u::fmt("%d %%", v));
        if (keep) save("voicekey_volume", std::to_string(v));
    }
    void show_time(int i) {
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
    }
    std::optional<Device> device(HWND h) const {
        auto& v = h == mic_ ? in_ : out_;
        int i = (int)SendMessageW(h, CB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)v.size()) return std::nullopt;
        return v[i];
    }
    void chosen(HWND h, const char* key) { if (auto d = device(h)) { save(key, d->id); save(Str(key) + "_name", d->name); } }

    // ------------------------------------------------ doing it
    void begin(int message, double len, std::function<void(const std::shared_ptr<Job>&)> work) {
        auto j = std::make_shared<Job>();
        j->message = message;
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
        if (wav_read(file(i), s, rate)) { even_out(s, rate); return true; }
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
        if (!load(i, s.sound, s.rate)) return;
        auto d = device(radio_);
        if (!d) { say("Choose the sound output that goes to the radio first.", true); return; }
        if (app_->rig_left_alone()) { say("WSJT-X has the radio. Turn off Tools > WSJT-X / JTDX link first.", true); return; }
        if (rig_panel_busy()) { say("Rig Control is transmitting, or saving or loading settings. Wait until it is done.", true); return; }
        s.out = *d;
        Str kind, model;
        int power = 0;
        if (rig_chosen(app_, kind, model, power)) {
            s.cmds = std::make_shared<RigCommands>(model, kind, power);
            if (!app_->rig_now()) { say("The radio is not connected, so nothing was sent.", true); return; }
        }
        s.get = [a = app_]() { return a->rig_now(); };
        const int gap = checked(repeat_) ? pause() : 0;
        double v = SendMessageW(vol_, TBM_GETPOS, 0, 0) / 100.0;
        for (auto& x : s.sound) x = (int16_t)std::lround(x * v);
        begin(i, (double)s.sound.size() / s.rate, [s, gap](const std::shared_ptr<Job>& j) { if (gap) j->pause = gap; j->act = SEND; send_message(j, s); });
    }
    void listen(int i) {
        if (busy()) { if (job_->act == LISTEN) { job_->stop = true; if (job_->message != i) next_ = [this, i]() { listen(i); }; } else say("Stop first."); return; }
        Samples s;
        int rate = RATE;
        if (!load(i, s, rate)) return;
        auto d = device(ear_);
        if (!d) { say("Choose the sound output to listen on first.", true); return; }
        begin(i, (double)s.size() / rate, [s, rate, d = *d](const std::shared_ptr<Job>& j) {
            j->act = LISTEN;
            Player p(d, s, rate);
            p.start();
            while (!j->stop && !p.done()) { j->at = (double)p.at() / rate; j->peak = level_at(s, p.at(), rate); Sleep(15); }
            j->say(j->stop ? "Stopped." : "Played. Nothing was transmitted.");
        });
    }
    void record(int i) {
        if (busy()) { if (job_->act == RECORD && job_->message == i) job_->stop = true; else say("Stop first."); return; }
        auto d = device(mic_);
        if (!d) { say("Choose the microphone first.", true); return; }
        if (u::file_exists(file(i)) && !ask(this, u::fmt("Message %d has a recording already", i) + (u::trim(text(name_[i])).empty() ? "" : " (" + u::trim(text(name_[i])) + ")") + ".\n\nRecord it again? The old one is replaced when you stop.")) return;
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
            trim(s, RATE);
            if (!u::write_file(path + ".new", wav_bytes(s, RATE)) || !MoveFileExW(u::W(path + ".new").c_str(), u::W(path).c_str(), MOVEFILE_REPLACE_EXISTING)) {
                u::remove_file(path + ".new");
                j->say("The recording could not be written to " + path, true);
                return;
            }
            Str t = u::fmt("Message %d is recorded%s.", i, full ? ", 2 minutes: the longest there is" : "");
            if (most < 300) j->say(t + " It is nearly silent: is this the right microphone?", true);
            else if (most >= 32700) j->say(t + " It was too loud at times: speak softer or lower the microphone in Windows.", true);
            else j->say(t + " Press Listen to hear it.");
        });
    }
    void remove(int i) {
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
        bool b = busy();
        if (b) state_.redraw();
        if (job_ && job_->done) {
            auto j = job_;
            job_ = nullptr;
            { std::lock_guard<std::mutex> g(j->mx); say(j->text, j->bad); }
            show_time(j->message);
            b = false;
        }
        if (b != was_busy_) {
            was_busy_ = b;
            for (HWND h : {mic_, radio_, ear_, vol_}) ui::enable(h, !b);
            meter_.redraw();
            ui::enable(stop_, b);
            state_.redraw();
        }
        if (b || job_ == nullptr) for (int i = 1; i <= MESSAGES; i++) {
            Str t = b && job_->act == RECORD && job_->message == i ? "Stop" : "Record";
            if (text(rec_[i]) != t) set_text(rec_[i], t);
        }
        if (!b && next_) { auto f = next_; next_ = nullptr; f(); }
    }
    void draw(Graphics& g, int w, int h) {
        int act = busy() ? job_->act.load() : IDLE;
        Color back = act == SEND ? Color(255, 0xa0, 0x18, 0x18) : act == RECORD ? Color(255, 0x7a, 0x4a, 0x00) : act == PAUSE ? Color(255, 0x1c, 0x5a, 0x34) : act == LISTEN ? Color(255, 0x1c, 0x44, 0x70) : Color(255, 0x30, 0x38, 0x40);
        g.Clear(back);
        Font f(L"Segoe UI", (REAL)S(act == IDLE ? 13 : 15), act == IDLE ? FontStyleRegular : FontStyleBold, UnitPixel);
        Str t = line_;
        double part = 0;
        if (act != IDLE) {
            double at = job_->at, len = job_->len;
            Str n = u::trim(text(name_[job_->message]));
            Str m = u::fmt("message %d", job_->message) + (n.empty() ? "" : ", " + n);
            auto clock = [](double s) { int x = (int)s; return u::fmt("%d:%02d", x / 60, x % 60); };
            { std::lock_guard<std::mutex> l(job_->mx); t = job_->bad ? job_->text : ""; }
            if (!t.empty()) {}
            else if (act == SEND) t = "ON THE AIR: " + m + "   " + clock(at) + " of " + clock(len + 0.5) + (job_->pause ? u::fmt("   (%d)", job_->count.load()) : "");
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

// While the window is open, F1 to F12 are its keys in every window of OpenLogBook, and what they usually do needs Shift.
static bool voice_key_keys(App* app, MSG& m) {
    const HWND root = GetAncestor(m.hwnd, GA_ROOT), above = GetWindow(root, GW_OWNER);
    if (!IsWindowEnabled(app->hwnd) || (above && !IsWindowEnabled(above))) return false;   // a dialog waits for an answer
    const bool foreign = !Window::from(root);   // a contest's window
    if (m.message == WM_CHAR && foreign && m.wParam > ' ') { g_win->typed(); return false; }
    if (m.message == WM_SYSKEYUP && m.wParam == VK_F10 && GetKeyState(VK_SHIFT) >= 0) return true;
    if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return false;
    if (m.wParam == VK_ESCAPE && foreign && g_win->sending()) { g_win->stop_now(); return true; }
    if (m.wParam < VK_F1 || m.wParam > VK_F12 || GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_MENU) < 0) return false;
    if (m.lParam & (1 << 30)) return true;      // held down
    const int n = (int)m.wParam - VK_F1 + 1;
    if (GetKeyState(VK_CONTROL) < 0) { if (n <= MESSAGES) g_win->press_listen(n); }
    else if (n <= MESSAGES) g_win->press(n);
    else if (n == 12) g_win->toggle_repeat();
    return true;
}
void open_voice_key(App* app) {
    if (g_win) { ShowWindow(g_win->hwnd, SW_RESTORE); SetForegroundWindow(g_win->hwnd); return; }
    if (app->rig_left_alone()) { info(app, "WSJT-X has the radio. Turn off Tools > WSJT-X / JTDX link to use Voice Key."); return; }
    new VoiceKey(app);
    first_look = [app](MSG& m) { return g_win && voice_key_keys(app, m); };
}
void close_voice_key() { if (g_win) { g_win->finish(); if (g_win->hwnd) DestroyWindow(g_win->hwnd); } }
void voice_key_receive() { if (g_win && g_win->sending()) g_win->halt(5); }
void voice_key_typed() { if (g_win) g_win->typed(); }
bool voice_key_stop() { if (!g_win || !g_win->sending()) return false; g_win->stop_now(); return true; }
bool voice_key_sending() { return g_win && g_win->sending(); }
Str voice_key_mode(const Str& mode) {   // the mode without the data mode Voice Key uses while it plays
    if (u::mono_seconds() > g_data) return mode;
    for (const char* e : {"-D", "-DATA"}) if (u::ends(mode, e)) return mode.substr(0, mode.size() - strlen(e));
    if (u::contains(mode, "PKT") || u::contains(mode, "DATA") || u::contains(mode, "DIG")) return u::contains(mode, "L") ? "LSB" : "USB";
    return mode;
}
