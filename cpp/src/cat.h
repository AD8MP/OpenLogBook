// Rig control: direct serial CAT (Icom CI-V, Kenwood/Elecraft ASCII, Yaesu new CAT, Yaesu 5-byte legacy),
// plus flrig (XML-RPC) and hamlib rigctld (TCP).
#pragma once
#include "util.h"
#include <atomic>
#include <mutex>
#include <stdexcept>

struct CatError : std::runtime_error { using std::runtime_error::runtime_error; };
struct ModeError : CatError { using CatError::CatError; };   // the radio answers, but did not take the mode

struct RadioDef { Str name, protocol, civ; int baud, stopbits, max_power; Str note; };
extern const std::vector<RadioDef> RADIOS;               // radios_gen.cpp
const RadioDef* radio_by_name(const Str& name);
extern const std::vector<int> BAUD_RATES;
std::vector<std::pair<Str, Str>> list_ports();           // (COM5, "USB Serial Device (COM5)")

struct Meters {
    bool has_tx = false, tx = false;
    std::optional<double> po_w, swr;
    std::optional<int> po_pct, s_raw, pwr_set;
    Str s_text;
    bool any() const { return has_tx || po_w || swr || s_raw || pwr_set; }
};
struct RigReading {
    double mhz = 0;
    Str mode;
    std::optional<int> power;    // RF power setting (W)
    Meters meters;
};

class Rig {
public:
    virtual ~Rig() {}
    virtual RigReading read() = 0;
    virtual void set_freq(double mhz) = 0;
    virtual void set_mode(const Str&, double) {}
    virtual void close() {}
    // For the Rig Control window: one command in the radio's own form, and its answer ("" = none). Icom: the bytes between the
    // addresses and FD; Kenwood and Yaesu: the text, ";" included; rigctld: the line; flrig: method|type|value.
    virtual Str raw(const Str& cmd, bool answer = true) { (void)cmd; (void)answer; throw CatError("this radio takes no typed commands"); }
    virtual void pump(int) {}                                                // take in what the radio sends by itself, for so many ms
    virtual void on_scope(std::function<void(const std::vector<uint8_t>&)>) {}   // each 27 00 frame of an Icom's spectrum scope
    virtual Str kind() const = 0;
    std::atomic<double> quiet{0};   // until then (mono_seconds) the main window does not ask it: the CW Keyer needs the connection on time
};

// Byte transport, so tests can inject a fake radio.
class Port {
public:
    virtual ~Port() {}
    virtual int read(uint8_t* buf, int n, int timeout_ms) = 0;   // bytes read (0 on timeout)
    virtual void write(const Str& data) = 0;
    virtual void flush_input() {}
    virtual void close() {}
};
std::unique_ptr<Port> open_serial(const Str& port, int baud, int stopbits, bool dtr, bool rts);

struct SerialOpts { int stopbits = 1; bool dtr = false, rts = false; int max_power = 100; bool read_power = false; };

class SerialRig : public Rig {
public:
    SerialRig(std::unique_ptr<Port> p, const SerialOpts& o);
    RigReading read() override;
    void set_freq(double mhz) override;
    void set_mode(const Str& display_mode, double mhz) override;
    void close() override;
    Str kind() const override { return protocol; }
    Str raw(const Str& cmd, bool answer = true) override;
    Str protocol;
protected:
    virtual RigReading do_read() = 0;
    virtual void do_set_freq(double mhz) = 0;
    virtual void do_set_mode(const Str&, double) {}
    virtual Str do_raw(const Str& cmd, bool answer) = 0;
    std::unique_ptr<Port> port_;
    std::mutex lock_;
    int max_power_ = 100;
    bool want_power_ = false;
};

class IcomRig : public SerialRig {
public:
    IcomRig(std::unique_ptr<Port> p, const Str& civ_hex, const SerialOpts& o);
    std::optional<std::vector<uint8_t>> transact(const std::vector<uint8_t>& payload, double timeout = 0.6,
                                                 int addr = -1, bool any_source = false);
    Meters read_meters();
    int detect_address(const std::vector<int>& candidates);   // -1 if not found
    bool want_meters = true;
    int addr;
    void pump(int ms) override;
    // Xiegu G90: Icom's data mode command is not among its commands. From firmware 1.80 on, 26 00 has mode, data and filter together.
    struct Mode { int mode = 0; bool data = false; int filter = 0; };
    bool g90 = false;
    std::optional<Mode> g90_mode() { std::lock_guard<std::mutex> g(lock_); return g90_get(); }                       // none: no answer
    void g90_mode(int mode, bool data, int filter) { std::lock_guard<std::mutex> g(lock_); g90_set(mode, data, filter); }   // returns when the radio is in it, or throws a ModeError
    void on_scope(std::function<void(const std::vector<uint8_t>&)> fn) override { std::lock_guard<std::mutex> g(lock_); scope_ = fn; }
protected:
    RigReading do_read() override;
    void do_set_freq(double mhz) override;
    void do_set_mode(const Str& mode, double mhz) override;
    Str do_raw(const Str& cmd, bool answer) override;
private:
    std::vector<uint8_t> rx_;                                            // received, not yet a whole frame
    std::function<void(const std::vector<uint8_t>&)> scope_;
    std::optional<std::vector<uint8_t>> read_frame(double deadline);
    std::optional<std::vector<uint8_t>> optional_cmd(const Str& key, const std::vector<uint8_t>& payload, size_t min_len);
    std::optional<Mode> g90_get();
    void g90_set(int mode, bool data, int filter);
    std::optional<std::vector<uint8_t>> ask(const std::vector<uint8_t>& payload, bool* refused = nullptr);
    int has_26_ = -1, no_26_ = 0;                                        // 1: the G90 knows command 26, 0: not, -1: not known yet
    Str last_mode_;
    bool data_supported_ = true;
    std::map<Str, int> fails_;
};

class AsciiRig : public SerialRig {
public:
    using SerialRig::SerialRig;
    std::optional<Str> cmd(const Str& text, const char* expect = nullptr, double timeout = 0.6);
protected:
    Str do_raw(const Str& cmd, bool answer) override;
};
class KenwoodRig : public AsciiRig {
public:
    KenwoodRig(std::unique_ptr<Port> p, const SerialOpts& o) : AsciiRig(std::move(p), o) { protocol = "kenwood"; }
protected:
    RigReading do_read() override;
    void do_set_freq(double mhz) override;
    void do_set_mode(const Str& mode, double mhz) override;
private:
    bool elecraft_data();
    bool da_supported_ = true;
};
class YaesuRig : public AsciiRig {
public:
    YaesuRig(std::unique_ptr<Port> p, const SerialOpts& o) : AsciiRig(std::move(p), o) { protocol = "yaesu"; }
protected:
    RigReading do_read() override;
    void do_set_freq(double mhz) override;
    void do_set_mode(const Str& mode, double mhz) override;
private:
    int digits_ = 9;
};
class Yaesu5Rig : public SerialRig {
public:
    Yaesu5Rig(std::unique_ptr<Port> p, const SerialOpts& o) : SerialRig(std::move(p), o) { protocol = "yaesu5"; }
protected:
    RigReading do_read() override;
    void do_set_freq(double mhz) override;
    void do_set_mode(const Str& mode, double mhz) override;
    Str do_raw(const Str& cmd, bool answer) override;
private:
    Str send(const std::vector<uint8_t>& b, size_t reply_len);
};

class FlrigRig : public Rig {
public:
    FlrigRig(const Str& host, int port) : url_(u::fmt("http://%s:%d/RPC2", host.c_str(), port ? port : 12345)) {}
    RigReading read() override;
    void set_freq(double mhz) override;
    void set_mode(const Str& display_mode, double mhz) override;
    Str kind() const override { return "flrig"; }
    Str raw(const Str& cmd, bool answer = true) override;
private:
    Str call(const Str& method, const Str& params_xml = "");
    Str url_;
};
class RigctldRig;
std::unique_ptr<Rig> make_net_rig(const Str& kind, const Str& host, const Str& port);   // flrig / rigctld
std::unique_ptr<Rig> make_cat_rig(const std::map<Str, Str>& settings, std::unique_ptr<Port> injected = nullptr);

int64_t bcd_to_int(const uint8_t* data, size_t n, bool little_endian = true);
std::vector<uint8_t> int_to_bcd(int64_t value, int nbytes, bool little_endian = true);
Str default_sideband(double mhz);
