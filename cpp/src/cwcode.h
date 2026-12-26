// Morse code: the letters, their timing (standard and Farnsworth), sound made from them, and the decoder. No windows and no
// devices here, so all of it can be tested by itself.
#pragma once
#include "util.h"
#include <complex>
#include <cstdint>
#include <deque>

namespace cw {
const char* pattern(char c);                    // ".-", nullptr: not a Morse character. '*' stands for SK sent as one
bool known(char c);                             // that, or a space
struct Timing { double dit, letter, word; };    // seconds: a dot, the gap between letters, the gap between words
Timing timing(double wpm, double overall = 0);  // letters at wpm. overall below it: Farnsworth, only the gaps grow
double letter_secs(char c, double dit);         // from its first dot or dash to the end of the last one
struct Placed { char c; double at, len; };      // where a letter begins
std::vector<Placed> place(const Str& text, const Timing& t, double* whole = nullptr);   // spaces are left out
typedef std::vector<int16_t> Samples;
void tone(Samples& out, size_t at, double secs, double hz, int rate, double level);     // with soft edges, no clicks
Samples sound(const Str& text, const Timing& t, double hz, int rate, double level);

// One signal: a filter at its pitch, as narrow as its speed allows, then dots, dashes and gaps by their lengths.
class Decoder {
public:
    static const int RATE = 8000;
    explicit Decoder(double hz = 600) { pitch(hz); }
    void pitch(double hz);
    double pitch() const { return hz_; }
    void feed(const int16_t* p, size_t n);
    Str take();                                 // what was read since the last time
    double wpm() const { return dit_ > 0 ? 2.4 / (dit_ + (inner_ > 0 ? inner_ : dit_)) : 0; }   // a filter shortens the one as it lengthens the other
    bool hearing() const { return open_; }      // something stands out of the noise
    void cut();                                 // the sound was interrupted: what was begun is finished
    void fresh();                               // another signal: nothing of the last one counts
    double squelch = 3.8;                       // how far the signal must stand out
private:
    struct Event { bool mark; double len; };
    void frame(double mag);
    void mark_ends(double len);
    void gap_grows(double len);
    void gap_ends(double len);
    void learn();
    void learn_gaps();
    void end_letter();
    double hz_ = 600;
    std::complex<double> turn_{1, 0}, step_{1, 0}, sum_{0, 0};
    int in_ = 0;
    std::deque<std::complex<double>> last_;
    double hi_ = 0, lo_ = 0;
    int frames_ = 0;
    bool open_ = false, on_ = false;
    int run_ = 0, before_ = 0;                  // frames in the present state; the mark that is not sure yet
    bool held_ = false;
    int gap_at_ = 0;
    double dit_ = 0, inner_ = 0, word_ = 0;                 // seconds; the shortest gap between words
    std::deque<double> marks_, gaps_;
    std::vector<Event> early_;                  // until the speed is known
    int odd_ = 0;                               // letters in a row that are none
    Str letter_, out_;
    bool letter_done_ = true, word_done_ = true, replay_ = false;
};

// The tones of the whole passband, for the display, and to find and follow a signal.
class Spectrum {
public:
    static const int SIZE = 1024, HOP = 400, LOW = 200, HIGH = 1200;   // 50 ms a row
    Spectrum();
    void feed(const int16_t* p, size_t n);
    std::deque<std::vector<float>> rows;        // 0 to 1, from LOW to HIGH Hz; the newest last. The reader empties it
    double strongest(double from, double to) const;   // Hz of the strongest signal that is keyed, 0: none
private:
    void row();
    std::vector<int16_t> buf_;
    std::vector<double> win_, mean_, square_;
    int seen_ = 0;
    double floor_ = 0;
};

class Reader {                                  // both, and the decoder follows its signal
public:
    void feed(const int16_t* p, size_t n);
    Decoder decoder;
    Spectrum tones;
    bool follow = true;
private:
    size_t fed_ = 0;
};
}  // namespace cw
