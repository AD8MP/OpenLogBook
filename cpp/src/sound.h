// The sound devices of this computer: their names, WAV files, playing, recording, and sound that is made while it plays.
// Used by Voice Key, the CW Keyer and the CW Decoder.
#pragma once
#include "util.h"
#include <windows.h>
#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <stdexcept>

namespace snd {
// Tests: files in this folder instead of sound devices. mic.wav is what the microphone hears; what is played is written to play_N.wav.
inline Str test_dir() { return u::env("HAMLOG_VOICE_TEST"); }

const int RATE = 16000;
// ---------------------------------------------------------------- sound files
typedef std::vector<int16_t> Samples;
inline Str wav_bytes(const Samples& s, int rate) {
    Str o = "RIFF";
    auto n = [&](uint32_t v, int b) { for (int i = 0; i < b; i++) o += (char)(v >> (8 * i)); };
    uint32_t size = (uint32_t)(s.size() * 2);
    n(36 + size, 4); o += "WAVEfmt "; n(16, 4); n(1, 2); n(1, 2); n(rate, 4); n(rate * 2, 4); n(2, 2); n(16, 2); o += "data"; n(size, 4);
    o.append((const char*)s.data(), size);
    return o;
}
inline bool wav_read(const Str& path, Samples& out, int& rate) {   // 16 bits, mono or stereo: also files from another program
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
inline std::map<Str, Str> endpoint_names() {   // the whole names: the older interface cuts them at 31 letters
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
inline std::vector<Device> devices(bool input) {
    std::vector<Device> out;
    if (!test_dir().empty()) {
        if (input) { out.push_back({"test-mic", "Test microphone", 0}); out.push_back({"test-radio-in", "Test USB Audio CODEC", 1}); }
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
inline bool radio_like(const Str& n) {   // the sound device of a radio or an interface, as far as its name tells
    Str l = u::lower(n);
    return u::contains(l, "usb audio codec") || u::contains(l, "usb audio device") || u::contains(l, "digirig") || u::contains(l, "signalink");
}
struct SoundError : std::runtime_error { using std::runtime_error::runtime_error; };
inline WAVEFORMATEX format(int rate) {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM; f.nChannels = 1; f.nSamplesPerSec = rate; f.wBitsPerSample = 16; f.nBlockAlign = 2; f.nAvgBytesPerSec = rate * 2;
    return f;
}
inline Str sound_reason(MMRESULT r) {
    if (r == MMSYSERR_ALLOCATED) return "another program has it";
    if (r == MMSYSERR_BADDEVICEID || r == MMSYSERR_NODRIVER) return "it is not connected";
    return u::fmt("Windows sound error %u", r);
}
inline int loudest(const int16_t* p, size_t n) { int m = 0; for (size_t i = 0; i < n; i++) m = std::max(m, std::abs((int)p[i])); return m; }
inline float& test_level() { static float v = 1; return v; }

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
    explicit Recorder(const Device& d, int rate = RATE, int ms = 100, int buffers = 8) : rate_(rate), count_(buffers), hdr_(buffers), buf_(buffers) {
        if (!test_dir().empty()) {
            const Str f = d.id == "test-mic" ? "mic.wav" : "radio.wav";
            int r;
            gain_ = d.id == "test-mic";
            if (!wav_read(u::path_join(test_dir(), f), mic_, r)) throw SoundError("no " + f);
            began_ = u::mono_seconds();
            return;
        }
        auto f = format(rate);
        if (auto r = waveInOpen(&h_, d.number, &f, 0, 0, CALLBACK_NULL)) throw SoundError(d.name + " could not be opened: " + sound_reason(r) + ".\n\nIf the microphone is there, look in Windows Settings > Privacy & security > Microphone whether desktop apps may use it");
        for (int i = 0; i < count_; i++) {
            buf_[i].resize(rate * ms / 1000);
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
            size_t upto = (size_t)((u::mono_seconds() - began_) * rate_);
            size_t from = out.size();
            for (; given_ < upto; given_++) out.push_back((int16_t)(mic_[given_ % mic_.size()] * (gain_ ? test_level() : 1.0f)));
            if (out.size() > from) peak = loudest(&out[from], out.size() - from);
            return;
        }
        int full = 0;
        while (hdr_[next_].dwFlags & WHDR_DONE) {
            if (++full == count_ && !ended_) lost = true;   // all were full: some sound found no place
            auto& h = hdr_[next_];
            auto* p = (const int16_t*)h.lpData;
            size_t n = h.dwBytesRecorded / 2;
            out.insert(out.end(), p, p + n);
            if (n) { peak = loudest(p, n); heard_ = u::mono_seconds(); }
            h.dwFlags &= ~(DWORD)WHDR_DONE;
            if (!ended_) if (auto r = waveInAddBuffer(h_, &h, sizeof h)) throw SoundError("The microphone stopped: " + sound_reason(r));
            next_ = (next_ + 1) % count_;
            if (full == count_ && !ended_) break;
            if (ended_ && ++last_ >= count_) return;
        }
        if (!ended_ && u::mono_seconds() - heard_ > 3) throw SoundError("No sound comes from the microphone: was it unplugged?");
    }
    void end(Samples& out, int& peak) { if (h_ && !ended_) { ended_ = true; waveInReset(h_); } take(out, peak); }
    bool lost = false;                             // the computer came too late, and sound was lost. The user of it resets it
private:
    void close() {
        if (!h_) return;
        waveInReset(h_);
        for (auto& h : hdr_) waveInUnprepareHeader(h_, &h, sizeof h);
        waveInClose(h_);
        h_ = nullptr;
    }
    HWAVEIN h_ = nullptr;
    int rate_, count_;
    std::vector<WAVEHDR> hdr_;
    std::vector<Samples> buf_;
    Samples mic_;
    bool gain_ = false;
    size_t given_ = 0;
    int next_ = 0, last_ = 0;
    bool ended_ = false;
    double heard_ = 0, began_ = 0;
};


class Stream {   // sound that is made while it plays, with as little delay as goes
public:
    Stream(const Device& d, int rate, int ms = 20, int buffers = 24) : rate_(rate), size_(rate * ms / 1000), test_(test_dir()), hdr_(buffers), buf_(buffers) {
        began_ = u::mono_seconds();
        if (!test_.empty()) { static std::atomic<int> count{0}; file_ = u::path_join(test_, u::fmt("live_%d_%s.wav", ++count, d.id.c_str())); return; }
        auto f = format(rate);
        if (auto r = waveOutOpen(&h_, d.number, &f, 0, 0, CALLBACK_NULL)) throw SoundError(d.name + " could not be opened: " + sound_reason(r));
        for (size_t i = 0; i < hdr_.size(); i++) {
            buf_[i].resize(size_);
            hdr_[i] = WAVEHDR{};
            hdr_[i].lpData = (LPSTR)buf_[i].data();
            hdr_[i].dwBufferLength = (DWORD)(size_ * 2);
            waveOutPrepareHeader(h_, &hdr_[i], sizeof(WAVEHDR));
            hdr_[i].dwFlags |= WHDR_DONE;
        }
    }
    ~Stream() {
        if (!test_.empty()) { u::write_file(file_, wav_bytes(all_, rate_)); return; }
        waveOutReset(h_);
        for (auto& h : hdr_) waveOutUnprepareHeader(h_, &h, sizeof h);
        waveOutClose(h_);
    }
    void put(const int16_t* p, size_t n) { wait_.insert(wait_.end(), p, p + n); pump(); }
    void flush() { while (!wait_.empty() && wait_.size() % size_) wait_.push_back(0); pump(); }   // also the last, shorter piece
    double queued() {                              // seconds of sound that are still to be heard
        if (!test_.empty()) { pump(); return std::max(0.0, end_ - u::mono_seconds()); }
        size_t n = wait_.size();
        for (auto& h : hdr_) if (!(h.dwFlags & WHDR_DONE)) n += size_;
        return (double)n / rate_;
    }
    int gaps = 0;                                  // how often it ran dry while it should have played
private:
    void pump() {
        if (!test_.empty()) {
            const double now = u::mono_seconds();
            if (wait_.empty()) return;
            if (end_ > 0 && end_ < now) gaps++;
            end_ = std::max(end_, now) + (double)wait_.size() / rate_;
            all_.insert(all_.end(), wait_.begin(), wait_.end());
            wait_.clear();
            return;
        }
        bool dry = true;
        for (auto& h : hdr_) if (!(h.dwFlags & WHDR_DONE)) dry = false;
        if (dry && played_ && wait_.size() >= size_) gaps++;
        while (wait_.size() >= size_ && (hdr_[next_].dwFlags & WHDR_DONE)) {
            auto& h = hdr_[next_];
            std::copy(wait_.begin(), wait_.begin() + size_, buf_[next_].begin());
            wait_.erase(wait_.begin(), wait_.begin() + size_);
            h.dwFlags &= ~(DWORD)WHDR_DONE;
            if (auto r = waveOutWrite(h_, &h, sizeof h)) { h.dwFlags |= WHDR_DONE; throw SoundError("The sound output stopped: " + sound_reason(r)); }
            next_ = (next_ + 1) % hdr_.size();
            played_ = true;
        }
    }
    int rate_;
    size_t size_, next_ = 0;
    Str test_, file_;
    std::vector<WAVEHDR> hdr_;
    std::vector<Samples> buf_;
    std::deque<int16_t> wait_;
    Samples all_;
    HWAVEOUT h_ = nullptr;
    bool played_ = false;
    double began_ = 0, end_ = 0;
};
}  // namespace snd
