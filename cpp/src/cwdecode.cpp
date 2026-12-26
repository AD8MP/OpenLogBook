// CW Decoder: listens to the radio's sound and writes the Morse code of one signal as text. A thread takes the sound and decodes it;
// the window shows the text and the tones, and says so when this computer is too slow for it.
#include "app.h"
#include "paintbox.h"
#include "rigctl.h"
#include "sound.h"
#include "cwcode.h"
#include "fkeys.h"

using namespace ui;
using namespace Gdiplus;

namespace {
struct Link {
    std::atomic<bool> stop{false}, done{false}, mute{false}, follow{true}, find{false}, hearing{false}, lost{false};
    std::atomic<double> pitch{600}, want{0}, wpm{0}, squelch{3.8};
    std::atomic<double> load{0}, first{0};       // part of one core the decoding takes; measured before it began
    std::mutex mx;
    Str text, problem;
    std::deque<std::vector<float>> rows;
};
double slowness() { const char* e = getenv("HAMLOG_CW_SLOW"); return e ? atof(e) : 0; }   // tests: as if the computer were so many times slower

void listen(const std::shared_ptr<Link>& l, const snd::Device& d) {
    try {
        const double slow = slowness();
        auto timed = [slow](const std::function<void()>& f) {
            const double t = u::mono_seconds();
            f();
            const double took = u::mono_seconds() - t;
            if (slow > 1) { Sleep((DWORD)(took * (slow - 1) * 1000)); return took * slow; }
            return took;
        };
        {   // two seconds of code made here: how long does it take?
            auto s = cw::sound("PARIS PARIS PARIS", cw::timing(25), 600, cw::Decoder::RATE, 0.3);
            s.resize(2 * cw::Decoder::RATE);
            cw::Reader r;
            l->first = timed([&]() { r.feed(s.data(), s.size()); }) / 2;
        }
        cw::Reader r;
        r.decoder.pitch(l->pitch);
        snd::Recorder in(d, cw::Decoder::RATE, 50, 40);
        snd::Samples s;
        double cost = 0, sound = 0;
        bool muted = false;
        while (!l->stop) {
            int peak = 0;
            in.take(s, peak);
            if (in.lost || s.size() > (size_t)cw::Decoder::RATE * 3 / 2) { in.lost = false; l->lost = true; if (s.size() > (size_t)cw::Decoder::RATE) s.erase(s.begin(), s.end() - cw::Decoder::RATE); }
            if (const double w = l->want.exchange(0)) { r.decoder.fresh(); r.decoder.pitch(w); }
            if (l->find.exchange(false)) if (const double f = r.tones.strongest(cw::Spectrum::LOW, cw::Spectrum::HIGH)) { r.decoder.fresh(); r.decoder.pitch(f); }
            r.follow = l->follow;
            r.decoder.squelch = l->squelch;
            if (l->mute) {                                  // our own transmission is not decoded
                if (!muted) { r.decoder.cut(); muted = true; }
                s.clear();
            } else muted = false;
            if (!s.empty()) {
                sound += (double)s.size() / cw::Decoder::RATE;
                cost += timed([&]() { r.feed(s.data(), s.size()); });
                s.clear();
                if (sound > 2) { l->load = cost / sound; cost = sound = 0; }
            }
            {
                std::lock_guard<std::mutex> g(l->mx);
                l->text += r.decoder.take();
                for (auto& x : r.tones.rows) l->rows.push_back(std::move(x));
                r.tones.rows.clear();
                while (l->rows.size() > 200) l->rows.pop_front();
            }
            l->pitch = r.decoder.pitch();
            l->wpm = r.decoder.wpm();
            l->hearing = r.decoder.hearing();
            Sleep(20);
        }
    } catch (std::exception& e) { std::lock_guard<std::mutex> g(l->mx); l->problem = e.what(); }
    l->done = true;
}

class CwDecoder;
CwDecoder* g_win = nullptr;

class CwDecoder : public Window {
public:
    explicit CwDecoder(App* app) : app_(app) {
        g_win = this;
        create("CW Decoder", 760, 520, nullptr, true, false, 560, 420);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        root.row_weight(2, 1);
        Grid* d = root.add_grid(0, 0, EW);
        d->hgap = S(8);
        d->col_weight(1, 1);
        d->add(label("Sound from"), 0, 0, text_w("Sound from") + S(4), line_h(), W_);
        in_ = combo({}, false, "", [this]() { chosen(); });
        d->add(in_, 0, 1, S(280), edit_h(), EW);
        follow_ = check("Follow the signal", u::get(app_->settings, "cwdec_follow", "1") == "1", [this]() { save("cwdec_follow", checked(follow_) ? "1" : "0"); if (link_) link_->follow = checked(follow_); });
        d->add(follow_, 0, 2, text_w("Follow the signal") + S(26), edit_h(), W_);
        d->add(button("Strongest signal", [this]() { if (link_) link_->find = true; }), 0, 3, button_w("Strongest signal"), button_h(), W_);
        tones_.create(this);
        tones_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        tones_.click = [this](int x, int) { RECT r; GetClientRect(tones_.hwnd, &r); if (link_ && r.right > 0) link_->want = std::clamp(LOW + (HIGH - LOW) * (double)x / r.right, LOW, HIGH); };
        root.add(tones_.hwnd, 1, 0, S(500), S(130), EW);
        text_ = memo("", true, f_mono_big);
        SendMessageW(text_, EM_SETLIMITTEXT, 200000, 0);
        root.add(text_, 2, 0, S(500), S(180), NSEW);
        state_ = label("", f_bold, SS_ENDELLIPSIS | SS_CENTERIMAGE);
        root.add(state_, 3, 0, S(500), line_h(f_bold) + S(4), EW);
        warn_ = label("", nullptr, 0);
        root.add(warn_, 4, 0, S(500), line_h() * 2 + S(4), EW);

        HMENU bar = CreateMenu(), m = CreatePopupMenu();
        menu_h_ = m;
        AppendMenuW(m, MF_STRING, 400, L"Clear the text");
        AppendMenuW(m, MF_STRING, 401, L"Copy all the text");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 402, L"Only strong signals");
        AppendMenuW(m, MF_STRING, 403, L"Normal");
        AppendMenuW(m, MF_STRING, 404, L"Also weak signals (more wrong letters)");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 405, L"Show the tones");
        AppendMenuW(m, MF_STRING, 406, L"Look for sound devices again");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 407, L"Close");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"Decoder");
        SetMenu(hwnd, bar);
        on_menu(400, [this]() { set_text(text_, ""); });
        on_menu(401, [this]() { SendMessageW(text_, EM_SETSEL, 0, -1); SendMessageW(text_, WM_COPY, 0, 0); SendMessageW(text_, EM_SETSEL, 1000000, 1000000); });
        for (int i = 0; i < 3; i++) on_menu(402 + i, [this, i]() { save("cwdec_level", std::to_string(i)); checks(); });
        on_menu(405, [this]() { save("cwdec_tones", showing() ? "0" : "1"); checks(); pic_.clear(); tones_.redraw(); });
        on_menu(406, [this]() { fill(); start(); });
        on_menu(407, [this]() { PostMessageW(hwnd, WM_CLOSE, 0, 0); });

        fill();
        start();
        checks();
        ask_pitch();
        on_close = [this]() { halt(); return true; };
        on_destroy = [this]() { halt(); if (g_win == this) g_win = nullptr; };
        destroy_later();
        show();
        set_timer(66, [this]() { tick(); });
        tick();
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_DEVICECHANGE && in_) { if (refill_) kill_timer(refill_); refill_ = after(1000, [this]() { refill_ = 0; const bool dead = !link_ || link_->done; fill(); if (dead) start(); }); }
        return Window::handle(msg, wp, lp);
    }

private:
    static constexpr double LOW = cw::Spectrum::LOW, HIGH = cw::Spectrum::HIGH;
    App* app_;
    HWND in_ = nullptr, follow_ = nullptr, text_ = nullptr, state_ = nullptr, warn_ = nullptr;
    HMENU menu_h_ = nullptr;
    PaintBox tones_;
    std::vector<snd::Device> devs_;
    std::shared_ptr<Link> link_;
    int refill_ = 0;
    std::deque<std::vector<float>> pic_;            // the newest first
    double drawn_ = 0, lost_at_ = -100, busy_since_ = 0, told_ = 0, cpu_at_ = 0, cpu_ = 0;
    ULONGLONG idle_ = 0, all_ = 0;
    bool slow_ = false;

    void save(const Str& k, const Str& v) {
        if (u::get(app_->settings, k) == v) return;
        app_->settings[k] = v;
        app_->log->set_settings({{k, v}});
    }
    bool showing() const { return u::get(app_->settings, "cwdec_tones", "1") == "1"; }
    int level() const { return (int)std::clamp<long long>(u::to_int(u::get(app_->settings, "cwdec_level")).value_or(1), 0, 2); }
    void checks() {
        CheckMenuRadioItem(menu_h_, 402, 404, 402 + level(), MF_BYCOMMAND);
        CheckMenuItem(menu_h_, 405, MF_BYCOMMAND | (showing() ? MF_CHECKED : MF_UNCHECKED));
        if (link_) link_->squelch = level() == 0 ? 6.0 : level() == 1 ? 3.8 : 2.9;
    }
    void fill() {
        devs_ = snd::devices(true);
        const Str id = u::get(app_->settings, "cwdec_in"), name = u::get(app_->settings, "cwdec_in_name");
        int at = -1;
        SendMessageW(in_, CB_RESETCONTENT, 0, 0);
        for (size_t i = 0; i < devs_.size(); i++) {
            SendMessageW(in_, CB_ADDSTRING, 0, (LPARAM)u::W(devs_[i].name).c_str());
            if (!id.empty() && devs_[i].id == id) at = (int)i;
        }
        for (size_t i = 0; i < devs_.size() && at < 0; i++) if (!name.empty() && devs_[i].name == name) at = (int)i;
        for (size_t i = 0; i < devs_.size() && at < 0; i++) if (snd::radio_like(devs_[i].name)) at = (int)i;
        SendMessageW(in_, CB_SETCURSEL, at, 0);
    }
    void chosen() {
        const int i = (int)SendMessageW(in_, CB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)devs_.size()) return;
        save("cwdec_in", devs_[i].id);
        save("cwdec_in_name", devs_[i].name);
        start();
    }
    void halt() {
        if (!link_) return;
        link_->stop = true;
        const double t = u::mono_seconds();
        while (!link_->done && u::mono_seconds() - t < 3) Sleep(10);
        link_ = nullptr;
    }
    void start() {
        const double pitch = link_ ? link_->pitch.load() : (double)std::clamp<long long>(u::to_int(u::get(app_->settings, "cwdec_pitch")).value_or(600), 200, 1200);
        halt();
        const int i = (int)SendMessageW(in_, CB_GETCURSEL, 0, 0);
        if (i < 0 || i >= (int)devs_.size()) return;
        link_ = std::make_shared<Link>();
        link_->pitch = pitch;
        link_->follow = checked(follow_);
        checks();
        std::thread([l = link_, d = devs_[i]]() { SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL); listen(l, d); }).detach();
    }
    void ask_pitch() {   // where the radio puts a signal it is tuned to
        Str kind, model;
        int power = 0;
        auto rig = app_->rig_now();
        if (!rig || app_->rig_left_alone() || !rig_chosen(app_, kind, model, power)) return;
        std::weak_ptr<Link> l = link_;
        std::thread([rig, kind, model, power, l]() {
            try {
                RigCommands c(model, kind, power);
                for (auto& it : c.items) if (it.name == "CW pitch") {
                    auto v = c.read(*rig, it);
                    if (!v) return;
                    const double hz = u::to_double(u::split_ws(c.show(it, *v)).at(0)).value_or(0);
                    if (auto k = l.lock()) if (hz >= LOW && hz <= HIGH) k->want = hz;
                    return;
                }
            } catch (std::exception&) {}
        }).detach();
    }
    void add_text(const Str& s) {
        const int n = GetWindowTextLengthW(text_);
        DWORD a = 0, b = 0;
        SendMessageW(text_, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
        SendMessageW(text_, WM_SETREDRAW, FALSE, 0);
        if (n > 60000) { SendMessageW(text_, EM_SETSEL, 0, 20000); SendMessageW(text_, EM_REPLACESEL, FALSE, (LPARAM)L""); a = b = 0; }
        const int m = GetWindowTextLengthW(text_);
        SendMessageW(text_, EM_SETSEL, m, m);
        SendMessageW(text_, EM_REPLACESEL, FALSE, (LPARAM)u::W(m ? s : u::trim(s) + (u::ends(s, " ") ? " " : "")).c_str());
        if (a != b) SendMessageW(text_, EM_SETSEL, a, b);   // what somebody is marking stays marked
        SendMessageW(text_, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(text_, nullptr, TRUE);
    }
    void measure(double now) {   // how busy the whole computer is
        if (now - cpu_at_ < 1) return;
        cpu_at_ = now;
        FILETIME i, k, us;
        if (!GetSystemTimes(&i, &k, &us)) return;
        auto n = [](const FILETIME& f) { return ((ULONGLONG)f.dwHighDateTime << 32) + f.dwLowDateTime; };
        const ULONGLONG idle = n(i), all = n(k) + n(us);
        if (all_ && all > all_) cpu_ = 1 - (double)(idle - idle_) / (all - all_);
        idle_ = idle;
        all_ = all;
        if (cpu_ < 0.9) busy_since_ = 0;
        else if (!busy_since_) busy_since_ = now;
    }
    void tick() {
        const double now = u::mono_seconds();
        measure(now);
        if (!link_) { set_text(state_, "Choose where the radio's sound comes in."); return; }
        link_->mute = keyer_sending() || app_->rig_tx;
        Str s, problem;
        size_t rows = 0;
        {
            std::lock_guard<std::mutex> g(link_->mx);
            s.swap(link_->text);
            problem = link_->problem;
            for (auto& r : link_->rows) { if (showing()) pic_.push_front(std::move(r)); rows++; }
            link_->rows.clear();
        }
        while (pic_.size() > 100) pic_.pop_back();
        if (!s.empty()) add_text(s);
        const double load = link_->load, first = link_->first;
        if (link_->lost.exchange(false)) lost_at_ = now;
        slow_ = load > 0.3 || first > 0.3 || busy_since_ > 0 || now - lost_at_ < 60;
        if (showing() && rows && now - drawn_ > (slow_ ? 0.5 : 0)) { drawn_ = now; tones_.redraw(); }
        if (!problem.empty()) set_text(state_, problem);
        else if (link_->mute) set_text(state_, "Transmitting: the decoder waits.");
        else set_text(state_, u::fmt("%.0f Hz", link_->pitch.load()) + (link_->wpm > 0 ? u::fmt("    %.0f WPM", link_->wpm.load()) : "") + (link_->hearing ? "    signal" : "    no signal") +
                                  (load > 0 ? load < 0.01 ? Str("    takes less than 1% of a processor core") : u::fmt("    takes %.0f%% of a processor core", load * 100) : ""));
        Str w;
        if (now - lost_at_ < 30) w = "This computer cannot keep up: sound was lost, so letters are missing. Close other programs and Rig Control, or set the scope there to slow.";
        else if (load > 0.6 || first > 0.6) w = "This computer is hardly fast enough for the decoder. Close other programs and Rig Control if letters are missing.";
        else if (busy_since_ > 0 && now - busy_since_ > 5) w = u::fmt("This computer is very busy (%.0f%%). If letters are missing, close other programs, or set the scope in Rig Control to slow.", cpu_ * 100);
        if (w.empty() ? now - told_ > 5 : true) {   // a warning stays long enough to be read
            if (!w.empty()) told_ = now;
            if (text(warn_) != w) { set_text(warn_, w); if (w.empty()) uncolor(warn_); else color(warn_, RGB(0x80, 0x20, 0), RGB(0xff, 0xe6, 0xb0)); }
        }
        const Str p = std::to_string((int)std::lround(link_->pitch));
        if (link_->hearing && now - saved_ > 20) { saved_ = now; save("cwdec_pitch", p); }
    }
    double saved_ = 0;
    void draw(Graphics& g, int w, int h) {
        g.Clear(Color(255, 0x10, 0x16, 0x20));
        Font f(L"Segoe UI", (REAL)S(11), FontStyleRegular, UnitPixel);
        SolidBrush ink(Color(255, 0xb0, 0xc0, 0xd0));
        const int foot = S(18), top = h - foot;
        if (!showing()) {
            StringFormat mid;
            mid.SetAlignment(StringAlignmentCenter);
            mid.SetLineAlignment(StringAlignmentCenter);
            g.DrawString(L"The tones are not shown. The decoder works.", -1, &f, RectF(0, 0, (REAL)w, (REAL)top), &mid, &ink);
        } else if (!pic_.empty() && top > 0) {
            const int n = (int)pic_[0].size(), rows = 100;
            std::vector<DWORD> px((size_t)n * rows, 0x101620);
            for (int y = 0; y < rows && y < (int)pic_.size(); y++)
                for (int x = 0; x < n && x < (int)pic_[y].size(); x++) {
                    const double v = pic_[y][x];
                    const int r = (int)(255 * std::clamp(v * 2.2 - 0.9, 0.0, 1.0)), gr = (int)(22 + 233 * std::clamp(v * 1.7 - 0.35, 0.0, 1.0)), b = (int)(32 + 200 * std::clamp(v * 1.6, 0.0, 1.0) * (1 - 0.6 * std::clamp(v * 2 - 1, 0.0, 1.0)));
                    px[(size_t)y * n + x] = (DWORD)(r << 16 | gr << 8 | b);
                }
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = n;
            bi.bmiHeader.biHeight = -rows;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            HDC dc = g.GetHDC();
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, 0, 0, w, top, 0, 0, n, rows, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
            g.ReleaseHDC(dc);
        }
        auto at = [&](double hz) { return (REAL)((hz - LOW) / (HIGH - LOW) * w); };
        for (int hz = 300; hz < 1200; hz += 100) {
            Pen p(Color(60, 255, 255, 255));
            g.DrawLine(&p, at(hz), 0.0f, at(hz), (REAL)top);
            const std::wstring t = std::to_wstring(hz) + (hz == 300 ? L" Hz" : L"");
            g.DrawString(t.c_str(), -1, &f, PointF(at(hz) - S(10), (REAL)top + S(1)), &ink);
        }
        if (link_) {
            Pen p(Color(255, 0xff, 0x50, 0x40), (REAL)S(2));
            const REAL x = at(link_->pitch), a = (REAL)S(5);
            g.DrawLine(&p, x - a * 1.4f, 0.0f, x - a * 1.4f, (REAL)top);
            g.DrawLine(&p, x + a * 1.4f, 0.0f, x + a * 1.4f, (REAL)top);
        }
    }
};
}  // namespace

void open_cw_decoder(App* app) {
    if (g_win) { ShowWindow(g_win->hwnd, SW_RESTORE); SetForegroundWindow(g_win->hwnd); return; }
    new CwDecoder(app);
}
void close_cw_decoder() { if (g_win && g_win->hwnd) DestroyWindow(g_win->hwnd); }
