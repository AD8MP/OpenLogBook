#include "cwcode.h"
#include <algorithm>
#include <cmath>

namespace cw {
static const double PI = 3.14159265358979323846;
static const std::map<char, const char*>& table() {
    static const std::map<char, const char*> T = {
        {'A', ".-"}, {'B', "-..."}, {'C', "-.-."}, {'D', "-.."}, {'E', "."}, {'F', "..-."}, {'G', "--."}, {'H', "...."}, {'I', ".."}, {'J', ".---"},
        {'K', "-.-"}, {'L', ".-.."}, {'M', "--"}, {'N', "-."}, {'O', "---"}, {'P', ".--."}, {'Q', "--.-"}, {'R', ".-."}, {'S', "..."}, {'T', "-"},
        {'U', "..-"}, {'V', "...-"}, {'W', ".--"}, {'X', "-..-"}, {'Y', "-.--"}, {'Z', "--.."},
        {'0', "-----"}, {'1', ".----"}, {'2', "..---"}, {'3', "...--"}, {'4', "....-"}, {'5', "....."}, {'6', "-...."}, {'7', "--..."}, {'8', "---.."}, {'9', "----."},
        {'.', ".-.-.-"}, {',', "--..--"}, {'?', "..--.."}, {'/', "-..-."}, {'=', "-...-"}, {'+', ".-.-."}, {'-', "-....-"}, {'(', "-.--."}, {')', "-.--.-"},
        {':', "---..."}, {'\'', ".----."}, {'"', ".-..-."}, {'@', ".--.-."}, {'*', "...-.-"}};
    return T;
}
const char* pattern(char c) { auto it = table().find((char)toupper((unsigned char)c)); return it == table().end() ? nullptr : it->second; }
bool known(char c) { return c == ' ' || pattern(c); }
static Str letter_of(const Str& p) {
    static const std::map<Str, char> R = [] { std::map<Str, char> r; for (auto& [c, s] : table()) r[s] = c; return r; }();
    auto it = R.find(p);
    if (it == R.end()) return "_";
    return it->second == '*' ? Str("<SK>") : Str(1, it->second);
}

// PARIS has 50 units: 31 inside its letters and 19 in the gaps. Farnsworth keeps the letters and stretches the 19 (ARRL, 1990).
Timing timing(double wpm, double overall) {
    const double dit = 1.2 / wpm;
    if (overall <= 0 || overall >= wpm) return {dit, 3 * dit, 7 * dit};
    const double rest = (60 * wpm - 37.2 * overall) / (overall * wpm);
    return {dit, 3 * rest / 19, 7 * rest / 19};
}
double letter_secs(char c, double dit) {
    const char* p = pattern(c);
    if (!p) return 0;
    int units = -1;
    for (; *p; p++) units += *p == '-' ? 4 : 2;
    return units * dit;
}
std::vector<Placed> place(const Str& text, const Timing& t, double* whole) {
    std::vector<Placed> v;
    double at = 0;
    bool first = true, space = false;
    for (char c : text) {
        if (c == ' ') { space = !first; continue; }
        if (!pattern(c)) continue;
        if (!first) at += space ? t.word : t.letter;
        const double len = letter_secs(c, t.dit);
        v.push_back({(char)toupper((unsigned char)c), at, len});
        at += len;
        first = space = false;
    }
    if (whole) *whole = at;
    return v;
}
void tone(Samples& out, size_t at, double secs, double hz, int rate, double level) {
    const size_t n = (size_t)std::lround(secs * rate), edge = std::min<size_t>(n / 2, rate / 200);   // 5 ms
    if (out.size() < at + n) out.resize(at + n);
    for (size_t i = 0; i < n; i++) {
        const size_t e = std::min(i, n - 1 - i);
        const double soft = e < edge ? 0.5 - 0.5 * std::cos(PI * e / edge) : 1;
        out[at + i] = (int16_t)std::lround(32767 * level * soft * std::sin(2 * PI * hz * i / rate));
    }
}
Samples sound(const Str& text, const Timing& t, double hz, int rate, double level) {
    Samples s;
    double whole = 0;
    for (auto& p : place(text, t, &whole)) {
        double at = p.at;
        for (const char* q = pattern(p.c); *q; q++) {
            const double len = (*q == '-' ? 3 : 1) * t.dit;
            tone(s, (size_t)std::lround(at * rate), len, hz, rate, level);
            at += len + t.dit;
        }
    }
    s.resize(std::max(s.size(), (size_t)(whole * rate)) + rate / 20);
    return s;
}

// ---------------------------------------------------------------- the decoder
static const int STEP = 40;                       // samples in a frame
static const double FRAME = STEP / 8000.0;        // 5 ms
void Decoder::pitch(double hz) {
    hz_ = hz;
    step_ = std::polar(1.0, -2 * PI * hz / RATE);
}
void Decoder::feed(const int16_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        sum_ += turn_ * (double)p[i];
        turn_ *= step_;
        if (++in_ < STEP) continue;
        in_ = 0;
        turn_ /= std::abs(turn_);
        const size_t wide = dit_ > 0 ? (size_t)std::clamp(std::lround(dit_ * 0.7 / FRAME), 3L, 16L) : 6;
        last_.push_back(sum_ / (double)STEP);
        sum_ = 0;
        while (last_.size() > wide) last_.pop_front();
        std::complex<double> all = 0;
        for (auto& z : last_) all += z;
        frame(std::abs(all) / last_.size());
    }
}
void Decoder::frame(double m) {
    if (++frames_ < 8) return;                    // the filter fills
    if (frames_ == 8) { hi_ = m; lo_ = m; }
    hi_ = m > hi_ ? hi_ + (m - hi_) * 0.4 : hi_ + (std::max(m, lo_) - hi_) * (open_ && on_ ? 0.012 : 0.005);
    const double middle = lo_ + (hi_ - lo_) * 0.5;
    if (m < middle || !open_) lo_ += (m - lo_) * (m < lo_ ? 0.03 : 0.01);
    open_ = hi_ > std::max(2.0, lo_ * squelch);
    const bool now = open_ && (on_ ? m > lo_ + (hi_ - lo_) * 0.42 : m > lo_ + (hi_ - lo_) * 0.55);
    // very short marks and gaps are noise: a state counts when it has lasted a third of a dot
    const int least = std::max(2, (int)std::lround((dit_ > 0 ? dit_ : 0.036) * 0.33 / FRAME));
    if (now == on_) {
        run_++;
        if (held_ && run_ >= least) {             // the change is real: what was before it has ended
            held_ = false;
            if (on_) gap_ends(before_ * FRAME); else mark_ends(before_ * FRAME);
        }
        if (!on_ && !held_) gap_grows(run_ * FRAME);
    } else if (held_) {                           // it was only a flicker
        run_ += before_ + 1;
        on_ = now;
        held_ = false;
    } else {
        before_ = run_;
        run_ = 1;
        on_ = now;
        held_ = true;
    }
}
// The longest dot and shortest dash are where the lengths, sorted, jump most.
static bool two_groups(std::vector<double> v, double& a, double& b, size_t& na, double least) {
    std::sort(v.begin(), v.end());
    double best = 0;
    size_t cut = 0;
    std::vector<double> l;
    for (double x : v) l.push_back(std::log(x));
    double all = 0;
    for (double x : l) all += x;
    double left = 0;
    for (size_t i = 1; i < v.size(); i++) {
        left += l[i - 1];
        const double ma = left / i, mb = (all - left) / (v.size() - i), s = (mb - ma) * (mb - ma) * i * (v.size() - i);
        if (s > best) { best = s; cut = i; }
    }
    if (!cut) return false;
    a = b = 0;
    for (size_t i = 0; i < v.size(); i++) (i < cut ? a : b) += v[i];
    a /= cut;
    b /= v.size() - cut;
    na = cut;
    return b / a >= least;
}
void Decoder::learn() {
    if (marks_.size() < 3) return;
    double a, b;
    size_t na;
    std::vector<double> v(marks_.begin(), marks_.end());
    if (two_groups(v, a, b, na, 1.9) && b / a < 5.5) {
        const size_t nb = v.size() - na;
        const double d = (a * na + b / 3 * nb) / (na + nb);
        if (dit_ > 0 || v.size() >= 5) dit_ = d;
        return;
    }
    double mean = 0;
    for (double x : v) mean += x;
    mean /= v.size();
    if (dit_ > 0) {                               // all alike: dots or dashes, whichever is nearer to what they were
        const double d = mean / dit_ < 1.75 ? mean : mean / 3;
        if (d / dit_ > 0.6 && d / dit_ < 1.6) dit_ += (d - dit_) * 0.3;
        else if (v.size() >= 8) dit_ = mean < 0.12 ? mean : mean / 3;
    } else if (v.size() >= 6) dit_ = mean < 0.12 ? mean : mean / 3;
}
void Decoder::learn_gaps() {
    word_ = 5 * dit_;
    if (gaps_.size() < 5) return;
    double a, b;
    size_t na;
    std::vector<double> v(gaps_.begin(), gaps_.end());
    std::sort(v.begin(), v.end());
    while (v.back() > 3.5 * v[(v.size() - 1) / 2]) v.pop_back();   // a pause; between words it is 7/3 of the usual gap, between letters
    if (two_groups(v, a, b, na, 1.6) && na >= 2) word_ = std::max(4.2 * dit_, std::sqrt(a * b));
    else {
        double mean = 0;
        for (double x : v) mean += x;
        mean /= v.size();
        if (mean > 4.5 * dit_) word_ = mean * 1.6;   // Farnsworth: only gaps between letters so far
    }
}
void Decoder::mark_ends(double len) {
    if (dit_ > 0 && len > 12 * dit_) { marks_.clear(); letter_.clear(); return; }   // a carrier, somebody tunes
    if (len > 1.2) { early_.clear(); return; }
    if (!replay_) {
        marks_.push_back(len);
        if (marks_.size() > 16) marks_.pop_front();
        const bool was = dit_ > 0;
        learn();
        if (!was) {
            early_.push_back({true, len});
            if (dit_ <= 0) return;
            replay_ = true;                       // the speed is known: now what came before it
            auto v = std::move(early_);
            early_.clear();
            for (size_t i = 0; i < v.size(); i++) {
                if (v[i].mark) mark_ends(v[i].len);
                else { gap_grows(v[i].len); gap_ends(v[i].len); }
            }
            replay_ = false;
            return;
        }
    }
    letter_ += len < 2 * dit_ ? '.' : '-';
    letter_done_ = word_done_ = false;
}
void Decoder::gap_grows(double len) {
    if (dit_ <= 0) {
        if (len > 1.5 && early_.size() >= 1 && early_.back().mark) {   // only a letter or two came: the likely reading
            double mean = 0;
            int n = 0;
            for (auto& e : early_) if (e.mark) { mean += e.len; n++; }
            if (n < 3) return;
            mean /= n;
            double a, b;
            size_t na;
            if (two_groups({marks_.begin(), marks_.end()}, a, b, na, 1.9)) dit_ = (a + b / 3) / 2;
            else dit_ = mean < 0.12 ? mean : mean / 3;
            replay_ = true;
            auto v = std::move(early_);
            early_.clear();
            for (auto& e : v) { if (e.mark) mark_ends(e.len); else { gap_grows(e.len); gap_ends(e.len); } }
            replay_ = false;
        } else return;
    }
    if (!letter_done_ && len > 2.1 * dit_) end_letter();
    if (word_ <= 0) learn_gaps();
    if (letter_done_ && !word_done_ && len > word_) { out_ += ' '; word_done_ = true; }
}
void Decoder::gap_ends(double len) {
    if (dit_ <= 0) { if (!early_.empty()) early_.push_back({false, len}); return; }
    if (len <= 2.1 * dit_) inner_ = inner_ > 0 ? inner_ + (len - inner_) * 0.15 : len;
    if (len > 2.1 * dit_ && len < 6) {
        gaps_.push_back(len);
        if (gaps_.size() > 20) gaps_.pop_front();
        learn_gaps();
    } else if (len > 3 && !replay_) while (marks_.size() > 4) marks_.pop_front();   // perhaps another station now
}
void Decoder::end_letter() {
    if (!letter_.empty()) {
        const Str l = letter_.size() > 8 ? Str("_") : letter_of(letter_);
        out_ += l;
        odd_ = l == "_" ? odd_ + 1 : 0;
        if (odd_ >= 3) { odd_ = 0; dit_ = inner_ = word_ = 0; marks_.clear(); gaps_.clear(); }   // the speed is wrong: learn it again
    }
    letter_.clear();
    letter_done_ = true;
}
Str Decoder::take() { Str s; s.swap(out_); return s; }
void Decoder::fresh() {
    cut();
    dit_ = inner_ = word_ = 0;
    marks_.clear();
    gaps_.clear();
    hi_ = lo_ = 0;
}
void Decoder::cut() {
    if (dit_ > 0) end_letter();
    if (!word_done_) out_ += ' ';
    word_done_ = letter_done_ = true;
    early_.clear();
    last_.clear();
    on_ = held_ = open_ = false;
    run_ = before_ = frames_ = 0;
}

void Reader::feed(const int16_t* p, size_t n) {
    decoder.feed(p, n);
    tones.feed(p, n);
    fed_ += n;
    if (!follow || fed_ < 4000) return;           // twice a second
    fed_ = 0;
    const double f = tones.strongest(decoder.pitch() - 60, decoder.pitch() + 60);
    if (f > 0 && std::fabs(f - decoder.pitch()) > 1) decoder.pitch(decoder.pitch() + (f - decoder.pitch()) * 0.6);
}

// ---------------------------------------------------------------- the tones
Spectrum::Spectrum() : win_(SIZE), mean_(SIZE / 2), square_(SIZE / 2) {
    for (int i = 0; i < SIZE; i++) win_[i] = 0.5 - 0.5 * std::cos(2 * PI * i / SIZE);
}
static void fft(std::vector<std::complex<double>>& a) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; i++) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const std::complex<double> w = std::polar(1.0, -2 * PI / len);
        for (size_t i = 0; i < n; i += len) {
            std::complex<double> t = 1;
            for (size_t k = 0; k < len / 2; k++, t *= w) {
                const auto u = a[i + k], v = a[i + k + len / 2] * t;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
            }
        }
    }
}
void Spectrum::feed(const int16_t* p, size_t n) {
    buf_.insert(buf_.end(), p, p + n);
    size_t at = 0;
    for (; at + SIZE <= buf_.size(); at += HOP) {
        std::vector<std::complex<double>> a(SIZE);
        for (int i = 0; i < SIZE; i++) a[i] = win_[i] * buf_[at + i];
        fft(a);
        const double share = std::max(0.03, 1.0 / ++seen_);   // about the last 1.5 seconds
        for (int i = 0; i < SIZE / 2; i++) {
            const double m = std::abs(a[i]) / (SIZE / 4);
            mean_[i] += (m - mean_[i]) * share;
            square_[i] += (m * m - square_[i]) * share;
            a[i] = m;
        }
        const double per = 8000.0 / SIZE;
        const int lo = (int)std::ceil(LOW / per), hi = (int)(HIGH / per);
        std::vector<double> s;
        for (int i = lo; i <= hi; i++) s.push_back(a[i].real());
        std::vector<double> q = s;
        std::nth_element(q.begin(), q.begin() + q.size() / 2, q.end());
        floor_ = seen_ == 1 ? q[q.size() / 2] : floor_ + (q[q.size() / 2] - floor_) * 0.05;
        std::vector<float> r;
        for (double m : s) r.push_back((float)std::clamp((20 * std::log10((m + 0.01) / (floor_ + 0.01)) + 3) / 45, 0.0, 1.0));
        rows.push_back(std::move(r));
        while (rows.size() > 200) rows.pop_front();
    }
    buf_.erase(buf_.begin(), buf_.begin() + at);
}
double Spectrum::strongest(double from, double to) const {
    const double per = 8000.0 / SIZE;
    const int lo = std::max(1, (int)std::ceil(from / per)), hi = std::min(SIZE / 2 - 2, (int)(to / per));
    int best = 0;
    double most = 0;
    for (int i = lo; i <= hi; i++) {
        const double var = std::max(0.0, square_[i] - mean_[i] * mean_[i]);
        if (mean_[i] < floor_ * 3 || mean_[i] < 2 || std::sqrt(var) < mean_[i] * 0.3) continue;   // a steady carrier is not CW
        if (mean_[i] > most) { most = mean_[i]; best = i; }
    }
    if (!best) return 0;
    const double a = mean_[best - 1], b = mean_[best], c = mean_[best + 1], d = a - 2 * b + c;
    return (best + (std::fabs(d) > 1e-9 ? std::clamp(0.5 * (a - c) / d, -0.5, 0.5) : 0)) * per;
}
}  // namespace cw
