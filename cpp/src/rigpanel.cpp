// Rig Control: everything the connected radio tells and takes, in one window. One thread talks to the radio over the same
// connection the main window uses; the window shows what it last heard. What the radio does not know is not shown.
#include "app.h"
#include "paintbox.h"
#include "rigfile.h"
#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <set>

using namespace ui;
using namespace Gdiplus;

namespace {
struct Ink { COLORREF day; operator COLORREF() const { return ink(day); } };   // for the present color scheme
const Ink INK{RGB(0x20, 0x20, 0x20)}, GREY{RGB(0x70, 0x70, 0x70)}, BLUE{RGB(0x23, 0x70, 0xcd)};
Color C(COLORREF c, int a = 255) { return Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }
double tx_limit() {   // seconds; a test may ask for less, never for more
    const char* e = getenv("HAMLOG_RIG_TX_SECONDS");
    double v = e ? atof(e) : 0;
    return v > 0 && v < 180 ? v : 180;
}
void draw_text(Graphics& g, const Str& s, const Font& f, Color c, RectF r, StringAlignment al = StringAlignmentNear) {
    StringFormat sf;
    sf.SetAlignment(al);
    sf.SetLineAlignment(StringAlignmentCenter);
    sf.SetTrimming(StringTrimmingEllipsisCharacter);
    sf.SetFormatFlags(StringFormatFlagsNoWrap);
    SolidBrush b(c);
    std::wstring w = u::W(s);
    g.DrawString(w.c_str(), -1, &f, r, &sf, &b);
}

struct Sweep { std::vector<uint8_t> pts; double lo = 0, hi = 0; bool out = false; int mode = 0; };

// Reading or setting everything, a little in each round.
struct Task {
    enum Step { MORE, PAUSE, DONE };                      // PAUSE: no answer, go on in the next round when the radio is still there
    std::function<Step(Rig&)> step;
    Str what;
    bool loading = false;
    std::atomic<int> at{0}, total{0};
};
struct Loaded { int done = 0; StrVec failed; };

// What the thread and the window share.
struct Link {
    struct Job { Str key; std::function<void(Rig&)> fn; };
    explicit Link(const RigCommands& c) : cmds(c) {}
    RigCommands cmds;
    std::function<std::shared_ptr<Rig>()> get;
    std::mutex mx;
    std::condition_variable cv;
    std::deque<Job> jobs;
    std::atomic<bool> stop{false}, done{false}, halt{false}, allow{false}, scope{false}, menu{false}, again{false};
    std::atomic<double> deadline{0};      // set while we may be transmitting: when that ends by itself
    // the memories still to be read
    std::map<int, int> written;           // item -> which of its changes was sent last (the thread's own)
    int mem_next = 0, mem_end = -1, mem_group = 0;
    std::shared_ptr<Task> task;
    std::shared_ptr<Task> now_doing() { std::lock_guard<std::mutex> g(mx); return task; }
    void end_task(const std::shared_ptr<Task>& t) { std::lock_guard<std::mutex> g(mx); if (task == t) task = nullptr; }
    // the scope, put together from its parts
    Sweep part;
    std::deque<Sweep> fresh;                              // those the window has not taken yet
    std::atomic<int> sweeps{0};
    void put(const Str& key, std::function<void(Rig&)> fn) {
        {
            std::lock_guard<std::mutex> g(mx);
            if (!key.empty()) for (auto& j : jobs) if (j.key == key) { j.fn = fn; return; }   // only the last of several changes counts
            jobs.push_back({key, fn});
        }
        cv.notify_all();
    }
    void frame(const std::vector<uint8_t>& f) {   // FE FE E0 94 27 00 | main/sub, part, parts, (mode, 2 frequencies, out of range,) points | FD
        if (f.size() < 11 || f[6]) return;
        int seq = (int)bcd_to_int(&f[7], 1), max = (int)bcd_to_int(&f[8], 1);
        size_t at = 9, end = f.size() - 1;
        std::lock_guard<std::mutex> g(mx);
        if (seq == 1) {
            size_t n = cmds.model.find("905") != Str::npos && (end - at) >= 14 && max > 1 && end - at == 14 ? 6 : 5;
            if (end < at + 2 + 2 * n) return;
            part = Sweep();
            part.mode = f[at];
            double a = bcd_to_int(&f[at + 1], n) / 1e6, b = bcd_to_int(&f[at + 1 + n], n) / 1e6;
            part.lo = part.mode == 0 ? a - b : a;
            part.hi = part.mode == 0 ? a + b : b;
            part.out = f[at + 1 + 2 * n] != 0;
            at += 2 + 2 * n;
        }
        if (part.hi <= part.lo) return;
        part.pts.insert(part.pts.end(), f.begin() + at, f.begin() + end);
        if (seq < max || part.pts.size() < 100) return;
        if (part.pts.size() < 1200) { fresh.push_back(part); if (fresh.size() > 200) fresh.pop_front(); sweeps++; }
        part = Sweep();
    }
};

struct News {   // what the thread tells the window after each round
    bool connected = false, tx = false, tx_known = false;
    Str text;                                             // a line for the status bar
    double mhz = 0, other = 0;
    Str mode;
    int filter = -1;
    std::vector<std::pair<int, std::optional<RigValue>>> vals;   // none: the radio refuses it now
    std::vector<std::pair<int, int>> settled;             // changed from here, and read back: item, which change
    std::vector<RigMemory> mems;
    int asked = 0, to_ask = 0;
    bool mem_done = false;
};
void tell(const std::shared_ptr<Link>& l, News n);        // to the window, if it is still there

void all_stop(Link& l, Rig& r) {
    bool ok = false;
    for (int i = 0; i < 3 && !ok; i++) {
        try { l.cmds.ptt(r, false); ok = true; } catch (std::exception&) { Sleep(100); }
    }
    if (l.cmds.has_cw) try { l.cmds.send_cw(r, ""); } catch (std::exception&) {}
    if (l.cmds.kind == "icom") try { r.raw(Str("\x28\0\0", 3)); } catch (std::exception&) {}
    if (ok) l.deadline = 0;
}

void work(std::shared_ptr<Link> l) {
    const RigCommands& c = l->cmds;
    const auto& items = c.items;
    std::shared_ptr<Rig> rig;
    std::vector<int> st(items.size(), 0), tries(items.size(), 0);   // st: 0 not asked, 1 knows it, 2 refused, 3 not there
    std::vector<std::optional<RigValue>> val(items.size());
    std::vector<size_t> used;                                       // the ones it knows, without meters and menu
    size_t rot = 0;
    int round = 0, fails = 0;
    bool scoping = false, scope_known = false, scope_was = true, data_was = false, tx = false;
    double rx_since = 0;
    Str mode;
    auto wait = [&](int ms) {
        std::unique_lock<std::mutex> g(l->mx);
        l->cv.wait_for(g, std::chrono::milliseconds(ms), [&] { return l->stop || l->halt || !l->jobs.empty(); });
    };
    auto waiting = [&]() { std::lock_guard<std::mutex> g(l->mx); return !l->jobs.empty(); };
    auto rest = [&]() { try { if (scoping) rig->pump(12); else Sleep(12); } catch (std::exception&) {} Sleep(1); };   // a radio is not asked without a pause
    auto scope_off = [&](Rig& r) {
        r.on_scope(nullptr);
        scoping = false;
        try { if (!data_was) r.raw(Str("\x27\x11\0", 3)); if (!scope_was) r.raw(Str("\x27\x10\0", 3)); } catch (std::exception&) {}
    };
    while (!l->stop) {
        auto now_rig = l->get();
        if (now_rig != rig) {
            rig = now_rig;
            scoping = false;
            std::fill(tries.begin(), tries.end(), 0);
            if (rig && l->deadline > 0) all_stop(*l, *rig);   // it went away while transmitting
        }
        News n;
        if (!rig) {
            n.text = "The radio is not connected.";
            tell(l, n);
            wait(300);
            std::lock_guard<std::mutex> g(l->mx);
            l->jobs.clear();
            l->halt = false;
            continue;
        }
        Rig& r = *rig;
        if (l->halt.exchange(false)) { if (l->deadline > 0) all_stop(*l, r); }
        for (int k = 0; k < 20 && !l->halt; k++) {   // what was changed in the window goes first
            Link::Job j;
            {
                std::lock_guard<std::mutex> g(l->mx);
                if (l->jobs.empty()) break;
                j = l->jobs.front();
                l->jobs.pop_front();
            }
            int i = j.key.size() > 1 && j.key[0] == '#' ? std::stoi(j.key.substr(1)) : -1;
            try { j.fn(r); }
            catch (std::exception& e) { n.text = (i >= 0 ? items[i].name + ": " : Str()) + (u::contains(e.what(), "NG") ? "the radio refused it" : e.what()); }
            if (i >= 0) {
                try { val[i] = c.read(r, items[i]); n.vals.push_back({i, val[i]}); } catch (std::exception&) {}
                n.settled.push_back({i, l->written[i]});
            }
            Sleep(1);
        }
        double now = u::mono_seconds();
        if (l->deadline > 0 && now > l->deadline) {
            all_stop(*l, r);
            n.text = "Transmitting was stopped: the time limit was reached.";
        }
        if (l->again.exchange(false)) { for (size_t i = 0; i < st.size(); i++) if (st[i] >= 2) st[i] = 0; std::fill(tries.begin(), tries.end(), 0); }
        try {
            round++;
            if (c.kind == "icom") {
                Str a = r.raw("\x03");
                if (a.size() < 6) throw CatError("No answer from the radio");
                n.mhz = bcd_to_int((const uint8_t*)a.data() + 1, a.size() - 1) / 1e6;
                if (round % 5 == 1) std::tie(n.mode, n.filter) = c.get_mode(r);
                try { Str t = r.raw(Str("\x1C\0", 2)); if (t.size() >= 3) { n.tx_known = true; n.tx = t[2] != 0; } } catch (CatError&) {}
            } else {
                RigReading q = r.read();
                n.mhz = q.mhz; n.mode = q.mode;
                n.tx_known = q.meters.has_tx; n.tx = q.meters.tx;
                try {
                    if (c.kind == "flrig") { n.tx = u::trim(r.raw("rig.get_ptt")) == "1"; n.tx_known = true; }
                    if (c.kind == "rigctld") { n.tx = u::trim(r.raw("t")) != "0"; n.tx_known = true; }
                } catch (CatError&) {}
            }
            tx = n.tx;
            if (tx) rx_since = 0;
            else if (!rx_since) rx_since = now;
            if (l->deadline > 0 && n.tx_known && rx_since && now - rx_since > 6) l->deadline = 0;   // the message is over
            if (!n.mode.empty() && n.mode != mode) {   // some things exist only in some modes
                mode = n.mode;
                for (size_t i = 0; i < st.size(); i++) if (st[i] == 2 && items[i].tab != "U" && tries[i] < 2) st[i] = 0;
            }
            if (round % 10 == 2) n.other = c.other_vfo(r);
            auto ask = [&](size_t i) {
                const RigItem& it = items[i];
                for (size_t k = 0; k < i; k++) if (st[k] == 1 && items[k].tab == it.tab && items[k].name == it.name && items[k].group == it.group) { st[i] = 3; return; }
                try {
                    auto v = c.read(r, it);
                    bool was = st[i] == 1;
                    st[i] = v ? 1 : 2;
                    if (v || was) { val[i] = v; n.vals.push_back({(int)i, v}); }
                    if (v && !was && it.tab != "M" && it.tab != "U" && std::find(used.begin(), used.end(), i) == used.end()) used.push_back(i);
                } catch (CatError&) {
                    if (++tries[i] >= 2) st[i] = 2;
                    if (tries[i] >= 2 && !(round % 2)) throw;   // is it still there at all?
                }
                rest();
            };
            int fresh = 0;
            for (size_t i = 0; i < items.size(); i++) {
                const Str& t = items[i].tab;
                if (t == "U" && !l->menu) continue;
                if (t == "M" && st[i] == 1) {   // meters: every round, those that mean something now
                    bool s = u::starts(items[i].name, "S") && items[i].name != "SWR";
                    bool volts = items[i].name == "Volts" || items[i].name == "Amps";
                    if (tx ? s && items[i].name == "S" : !s && !volts && items[i].name != "Busy" && items[i].name != "Overload") continue;
                    if (!items[i].choices.empty() && round % 4) continue;
                    if (volts && !tx && round % 8) continue;
                    ask(i);
                    continue;
                }
                n.to_ask++;
                if (st[i]) { n.asked++; continue; }
                if (fresh < 6 && !waiting()) { fresh++; ask(i); }
            }
            if (!fresh && !used.empty()) for (int k = 0; k < 2 && k < (int)used.size(); k++) ask(used[rot++ % used.size()]);
            for (int k = 0; k < 4; k++) {   // memories
                int ch, gr;
                {
                    std::lock_guard<std::mutex> g(l->mx);
                    if (l->mem_next > l->mem_end || !l->jobs.empty()) break;
                    ch = l->mem_next++; gr = l->mem_group;
                    n.mem_done = l->mem_next > l->mem_end;
                }
                if (auto m = c.read_memory(r, gr, ch)) n.mems.push_back(*m);
                rest();
            }
            if (auto t = tx ? nullptr : l->now_doing()) {   // never while transmitting
                double t0 = u::mono_seconds();
                while (u::mono_seconds() - t0 < 0.4 && !l->stop && !l->halt && !waiting() && l->now_doing() == t) {
                    auto s = t->step(r);
                    if (s == Task::DONE) l->end_task(t);
                    if (s != Task::MORE) break;
                    rest();
                }
            }
            if (l->scope != scoping) {
                if (scoping) scope_off(r);
                else try {
                    Str a = r.raw("\x27\x10"), b = r.raw("\x27\x11");
                    if (!scope_known) { scope_was = a.size() > 2 && a[2]; data_was = b.size() > 2 && b[2]; }   // not after a lost connection
                    scope_known = true;
                    r.on_scope([l](const std::vector<uint8_t>& f) { l->frame(f); });
                    scoping = true;
                    if (!scope_was) r.raw("\x27\x10\x01");
                    r.raw("\x27\x11\x01");
                } catch (CatError&) {
                    scope_off(r);
                    l->scope = false;
                    n.text = "The radio did not turn its scope data on. It needs a USB connection at 115200 baud, with CI-V USB not linked to REMOTE.";
                }
            }
            fails = 0;
            n.connected = true;
        } catch (std::exception& e) {
            n.connected = ++fails < 2;
            if (!n.connected) n.text = e.what();
            tell(l, n);
            wait(200);
            continue;
        }
        tell(l, n);
        if (auto t = tx ? nullptr : l->now_doing()) { wait(5); continue; }   // everything is being read or set: no idling
        if (!scoping) { wait(c.kind == "flrig" ? 250 : 120); continue; }
        try { for (int k = 0; k < 4 && !l->stop && !l->halt && !waiting(); k++) { r.pump(30); Sleep(2); } }
        catch (std::exception&) { wait(200); }   // the connection broke: the next round says so
    }
    if (rig) {
        if (l->deadline > 0) all_stop(*l, *rig);
        if (scoping) scope_off(*rig);
        rig->on_scope(nullptr);
    }
    l->done = true;
}

// A line of text to type.
std::optional<Str> ask_text(Window* parent, const Str& title, const Str& what, const Str& now, const Str& hint) {
    Window w;
    w.create(title, 420, 130, parent, false, true);
    w.root.margin = S(12);
    w.root.vgap = S(6);
    w.root.col_weight(0, 1);
    std::optional<Str> out;
    w.root.add(w.label(what), 0, 0, S(390), line_h(), EW);
    HWND e = w.edit(now);
    w.root.add(e, 1, 0, S(390), edit_h(), EW);
    if (!hint.empty()) w.root.add(w.label(hint, f_small), 2, 0, S(390), line_h(f_small), EW);
    Grid* b = w.root.add_grid(3, 0, E_);
    b->hgap = S(6);
    auto ok = [&]() { out = text(e); w.close(1); };
    b->add(w.button("OK", ok), 0, 0, S(90), button_h());
    b->add(w.button("Cancel", [&]() { w.close(0); }), 0, 1, S(90), button_h());
    w.on_enter = ok;
    w.center_on(parent);
    SetFocus(e);
    w.after(20, [e]() { SendMessageW(e, EM_SETSEL, 0, 0); SendMessageW(e, EM_SCROLLCARET, 0, 0); SendMessageW(e, EM_SETSEL, 0, -1); });   // once the box has its size
    w.run_modal();
    return out;
}

// Sliders, switches and choices, painted: as many columns as fit, only what the radio knows.
class Panel {
public:
    struct State { bool known = false, now = false; RigValue v; double hold = 0; int change = 0; };
    PaintBox box;
    std::vector<int> items;                     // in this order; those not known are passed over
    bool headings = false;
    Str empty = "Asking the radio...";
    std::function<void(int, const RigValue&)> set;
    std::function<void(const Str&)> say;
    void create(Window* w, const RigCommands* c, std::vector<State>* s) {
        win_ = w; c_ = c; st_ = s;
        box.create(w, WS_VSCROLL | WS_TABSTOP);
        box.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        box.click = [this](int x, int y) { click(x, y); };
        box.move = [this](int x, int) { if (drag_ >= 0) { if (GetKeyState(VK_LBUTTON) & 0x8000) slide(x); else drag_ = -1; } };
        box.up = [this]() { drag_ = -1; };
        box.wheel = [this](int d, bool) { scroll(top_ - d * S(60) / 120); };
        box.key = [this](int vk) { key(vk); };
        box.vscroll = [this](int code) {
            SCROLLINFO si{sizeof si, SIF_ALL, 0, 0, 0, 0, 0};
            GetScrollInfo(box.hwnd, SB_VERT, &si);
            int p = si.nPos;
            if (code == SB_LINEUP) p -= S(28); else if (code == SB_LINEDOWN) p += S(28);
            else if (code == SB_PAGEUP) p -= (int)si.nPage; else if (code == SB_PAGEDOWN) p += (int)si.nPage;
            else if (code == SB_THUMBTRACK || code == SB_THUMBPOSITION) p = si.nTrackPos;
            else if (code == SB_TOP) p = 0; else if (code == SB_BOTTOM) p = si.nMax;
            scroll(p);
        };
    }
    void scroll(int p) { top_ = p; box.redraw(); }
    void set_mode(const Str& m) { mode_ = m; }
private:
    struct Cell { int i; RectF r; };
    std::vector<Cell> cells_;
    Window* win_ = nullptr;
    const RigCommands* c_ = nullptr;
    std::vector<State>* st_ = nullptr;
    int top_ = 0, sel_ = -1, drag_ = -1;
    Str mode_;
    RectF track(const RectF& r) const { float a = r.Width * 0.44f; return RectF(r.X + a, r.Y, r.Width * 0.33f, r.Height); }
    void draw(Graphics& g, int w, int h) {
        g.Clear(C(theme.bg));
        Font f(L"Segoe UI", (REAL)S(12), FontStyleRegular, UnitPixel), fb(L"Segoe UI", (REAL)S(12), FontStyleBold, UnitPixel);
        int rows = 0, cols = std::max(1, w / S(330)), rh = S(27), cw = w / cols, col = 0;
        cells_.clear();
        Str group;
        std::vector<std::pair<Str, int>> heads;
        for (int i : items) {
            if (!(*st_)[i].known) continue;
            const RigItem& it = c_->items[i];
            if (headings && it.group != group) {
                if (col) { rows++; col = 0; }
                group = it.group;
                heads.push_back({group, rows++});
            }
            cells_.push_back({i, RectF((REAL)(col * cw), (REAL)(rows * rh), (REAL)cw, (REAL)rh)});
            if (++col == cols) { col = 0; rows++; }
        }
        if (col) rows++;
        int total = rows * rh;
        top_ = std::max(0, std::min(top_, total - h));
        SCROLLINFO si{sizeof si, SIF_ALL, 0, std::max(0, total - 1), (UINT)h, top_, 0}, was{sizeof si, SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(box.hwnd, SB_VERT, &was);
        if (was.nMax != si.nMax || was.nPage != si.nPage || was.nPos != si.nPos) SetScrollInfo(box.hwnd, SB_VERT, &si, TRUE);
        if (cells_.empty()) { draw_text(g, empty, f, C(GREY), RectF((REAL)S(8), 0, (REAL)w, (REAL)S(30))); return; }
        for (auto& [t, row] : heads) draw_text(g, t, fb, C(BLUE), RectF((REAL)S(6), (REAL)(row * rh - top_ + S(3)), (REAL)w, (REAL)rh));
        bool focus = GetFocus() == box.hwnd;
        for (auto& cell : cells_) {
            cell.r.Y -= top_;
            RectF r = cell.r;
            if (r.GetBottom() < 0 || r.Y > h) continue;
            const RigItem& it = c_->items[cell.i];
            const State& s = (*st_)[cell.i];
            bool live = s.now && !(it.flags & (RigItem::RO | RigItem::LOCK));
            if (focus && cell.i == sel_) { SolidBrush b(C(BLUE, 40)); g.FillRectangle(&b, r); }
            Color ink = C(live ? INK : GREY);
            draw_text(g, it.name, f, ink, RectF(r.X + S(6), r.Y, r.Width * 0.44f - S(8), r.Height));
            Str val = s.now ? c_->show(it, s.v, mode_) : "--";
            RectF t = track(r);
            float mid = r.Y + r.Height / 2;
            bool wide = it.is_text() || (!it.choices.empty() && !it.is_switch()) || (it.flags & (RigItem::RO | RigItem::LOCK));
            if (it.is_switch() && !(it.flags & (RigItem::RO | RigItem::LOCK))) {
                bool on = s.now && s.v.n == 1;
                RectF b(t.X, mid - S(8), (REAL)S(34), (REAL)S(16));
                GraphicsPath p;
                p.AddArc(b.X, b.Y, b.Height, b.Height, 90, 180);
                p.AddArc(b.GetRight() - b.Height, b.Y, b.Height, b.Height, 270, 180);
                p.CloseFigure();
                SolidBrush fill(on ? C(BLUE) : C((theme.night ? RGB(0x60, 0x60, 0x60) : RGB(0xb8, 0xb8, 0xb8)))), knob(Color(255, 255, 255, 255));
                g.FillPath(&fill, &p);
                g.FillEllipse(&knob, on ? b.GetRight() - b.Height + S(2) : b.X + S(2), b.Y + S(2), b.Height - S(4), b.Height - S(4));
                draw_text(g, val, f, ink, RectF(b.GetRight() + S(6), r.Y, (REAL)S(60), r.Height));
            } else if (wide) {
                RectF b(t.X, r.Y + S(3), r.GetRight() - t.X - S(10), r.Height - S(6));
                if (live) {
                    SolidBrush white(C(theme.box));
                    Pen edge(C((theme.night ? RGB(0x60, 0x60, 0x60) : RGB(0xa0, 0xa0, 0xa0))));
                    g.FillRectangle(&white, b);
                    g.DrawRectangle(&edge, b);
                    if (!it.is_text()) {
                        PointF tri[] = {{b.GetRight() - S(14), mid - S(2)}, {b.GetRight() - S(6), mid - S(2)}, {b.GetRight() - S(10), mid + S(3)}};
                        SolidBrush k(ink);
                        g.FillPolygon(&k, tri, 3);
                    }
                }
                draw_text(g, val, f, ink, RectF(b.X + S(4), b.Y, b.Width - S(it.is_text() ? 6 : 18), b.Height));
            } else {
                double x = it.hi > it.lo ? std::clamp((s.v.n - it.lo) / (double)(it.hi - it.lo), 0.0, 1.0) : 0;
                Pen line(C((theme.night ? RGB(0x60, 0x60, 0x60) : RGB(0xb0, 0xb0, 0xb0))), (REAL)S(4)), done(C(live ? BLUE : GREY), (REAL)S(4));
                line.SetStartCap(LineCapRound); line.SetEndCap(LineCapRound); done.SetStartCap(LineCapRound);
                float a = t.X + S(6), e = t.GetRight() - S(6), k = a + (float)x * (e - a);
                g.DrawLine(&line, a, mid, e, mid);
                if (s.now) {
                    g.DrawLine(&done, a, mid, k, mid);
                    SolidBrush kb(C(live ? BLUE : GREY));
                    g.FillEllipse(&kb, k - S(6), mid - S(6), (REAL)S(12), (REAL)S(12));
                }
                draw_text(g, val, f, ink, RectF(t.GetRight() + S(6), r.Y, r.GetRight() - t.GetRight() - S(8), r.Height));
            }
        }
    }
    const Cell* cell(int i) const { for (auto& c : cells_) if (c.i == i) return &c; return nullptr; }
    bool may(int i) {
        const RigItem& it = c_->items[i];
        if (it.flags & RigItem::LOCK) { say(it.name + " is only shown: changing it from here could cut the connection or put the radio on the air."); return false; }
        return !(it.flags & RigItem::RO) && (*st_)[i].now;
    }
    void change(int i, int n) {
        const RigItem& it = c_->items[i];
        State& s = (*st_)[i];
        if (it.choices.empty()) n = std::clamp(n, it.lo, it.hi);
        if (n == s.v.n) return;
        s.v.n = n;
        s.hold = u::mono_seconds() + 1.5;
        set(i, s.v);
        box.redraw();
    }
    void slide(int x) {
        const Cell* c = cell(drag_);
        if (!c) return;
        RectF t = track(c->r);
        const RigItem& it = c_->items[drag_];
        double f = std::clamp((x - (t.X + S(6))) / (double)(t.Width - S(12)), 0.0, 1.0);
        change(drag_, it.lo + (int)std::lround(f * (it.hi - it.lo)));
    }
    void click(int x, int y) {
        for (auto& c : cells_) {
            if (!c.r.Contains((REAL)x, (REAL)y)) continue;
            sel_ = c.i;
            box.redraw();
            if (x < track(c.r).X - S(4) || !may(c.i)) return;
            const RigItem& it = c_->items[c.i];
            if (!it.is_text() && it.choices.empty()) { drag_ = c.i; slide(x); }
            else { ReleaseCapture(); open(c.i); }
            return;
        }
    }
    void open(int i) {   // a switch turns over, a choice opens, a text is typed
        const RigItem& it = c_->items[i];
        State& s = (*st_)[i];
        if (it.is_switch()) { change(i, s.v.n ? 0 : 1); return; }
        if (it.is_text() || it.choices.empty()) {
            Str hint = it.is_text() ? c_->hint(it) : u::fmt("%d to %d, in the radio's own steps", it.lo, it.hi);
            auto t = ask_text(win_, it.name, it.name + ":", it.is_text() ? s.v.text : std::to_string(s.v.n), hint);
            if (!t) return;
            try {
                RigValue v = c_->parse(it, *t);
                if (!it.is_text()) { change(i, v.n); return; }
                s.v.text = v.text;
                s.hold = u::mono_seconds() + 1.5;
                set(i, v);
                box.redraw();
            } catch (std::exception& e) { warn(win_, e.what()); }
            return;
        }
        const Cell* c = cell(i);
        if (!c) return;
        HMENU m = CreatePopupMenu();
        for (size_t k = 0; k < it.choices.size(); k++)
            AppendMenuW(m, MF_STRING | (it.choices[k].first == s.v.n ? MF_CHECKED : 0) | (k && k % 25 == 0 ? MF_MENUBARBREAK : 0), k + 1, u::W(it.choices[k].second).c_str());
        POINT p{(LONG)track(c->r).X, (LONG)c->r.GetBottom()};
        ClientToScreen(box.hwnd, &p);
        int k = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, win_->hwnd, nullptr);
        DestroyMenu(m);
        if (k > 0) change(i, it.choices[k - 1].first);
    }
    void key(int vk) {
        if (cells_.empty()) return;
        size_t at = 0;
        while (at < cells_.size() && cells_[at].i != sel_) at++;
        if (at == cells_.size()) { sel_ = cells_[0].i; box.redraw(); return; }
        if (vk == VK_UP || vk == VK_DOWN) {
            if (vk == VK_UP && at) at--; else if (vk == VK_DOWN && at + 1 < cells_.size()) at++;
            sel_ = cells_[at].i;
            RECT rc; GetClientRect(box.hwnd, &rc);
            if (cells_[at].r.Y < 0) scroll(top_ + (int)cells_[at].r.Y);
            else if (cells_[at].r.GetBottom() > rc.bottom) scroll(top_ + (int)cells_[at].r.GetBottom() - rc.bottom);
            box.redraw();
            return;
        }
        const RigItem& it = c_->items[sel_];
        int d = vk == VK_LEFT ? -1 : vk == VK_RIGHT ? 1 : vk == VK_NEXT ? -10 : vk == VK_PRIOR ? 10 : 0;
        if ((!d && vk != VK_SPACE) || !may(sel_)) return;
        if (!d) { open(sel_); return; }
        int n = (*st_)[sel_].v.n;
        if (it.is_text()) return;
        if (it.choices.empty()) { change(sel_, n + d); return; }
        int k = 0;
        while (k < (int)it.choices.size() && it.choices[k].first != n) k++;
        k = std::clamp(k + (d > 0 ? 1 : -1), 0, (int)it.choices.size() - 1);
        change(sel_, it.choices[k].first);
    }
};

class RigPanel;
RigPanel* g_win = nullptr;

class RigPanel : public Window {
public:
    RigPanel(App* app, const Str& kind, const Str& model, int power)
        : app_(app), link_(std::make_shared<Link>(RigCommands(model, kind, power))), c_(link_->cmds) {
        g_win = this;
        st_.resize(c_.items.size());
        can_tx_ = !u::contains(model, "(receiver)");
        create("Rig Control - " + model, 1120, 740, nullptr, true, false, 930, 620);
        root.margin = S(8);
        root.vgap = S(5);
        root.col_weight(0, 1);

        Grid* top = root.add_grid(0, 0, EW);
        top->hgap = S(8);
        top->col_weight(1, 1);
        freq_.create(this);
        freq_.paint = [this](Graphics& g, int w, int h) { draw_freq(g, w, h); };
        freq_.wheel = [this](int d, bool) { spin(d > 0 ? 1 : -1); };
        freq_.click = [this](int x, int y) { RECT r; GetClientRect(freq_.hwnd, &r); if (digit_at(x) >= 0) spin(y < r.bottom / 2 ? 1 : -1, x); };
        top->add(freq_.hwnd, 0, 0, S(400), S(104), W_);
        meters_.create(this);
        meters_.paint = [this](Graphics& g, int w, int h) { draw_meters(g, w, h); };
        top->add(meters_.hwnd, 0, 1, S(300), S(104), NSEW);

        Grid* bar = root.add_grid(1, 0, EW);
        bar->hgap = S(6);
        int col = 0;
        const int eh = edit_h();
        auto put = [&](const Str& name, HWND h, int w) {
            HWND l = label(name);
            bar->add(l, 0, col++, text_w(name), line_h(), W_);
            bar->add(h, 0, col++, w, eh, W_);
            return l;
        };
        band_ = combo(c_.bands, false, "", [this]() {
            Str b = combo_text(band_);
            hold_ = u::mono_seconds() + 1.5;
            link_->put("band", [this, l = link_, b](Rig& r) { l->cmds.band(r, b); });
        });
        put("Band", band_, edit_w(9));
        mode_ = combo(c_.modes, false, "", [this]() { mode_picked(); });
        put("Mode", mode_, edit_w(12));
        if (c_.has_filter) {
            filter_ = combo({"FIL1", "FIL2", "FIL3"}, false, "", [this]() { mode_picked(); });
            filter_lbl_ = put("Filter", filter_, edit_w(8));
        }
        if (c_.scope) {
            scope_on_ = check("Scope", u::get(app_->settings, "rigctl_scope", "1") == "1", [this]() { scope_ticked(true); });
            bar->add(scope_on_, 0, col++, text_w("Scope") + S(26), eh, W_);
        }
        bar->col_weight(col++, 1);
        bar->add(label(""), 0, col - 1, S(4), line_h(), EW);
        if (can_tx_) {
            allow_ = check("Allow transmit", false, [this]() { allow_ticked(); });
            bar->add(allow_, 0, col++, text_w("Allow transmit") + S(26), eh, W_);
            ptt_ = button("Transmit", [this]() { ptt(!on_air()); });
            bar->add(ptt_, 0, col++, button_w("Stop transmitting"), button_h(), W_);
            if (c_.has_tune) {
                tune_ = button("Tune antenna", [this]() { transmit("Tuning", [](RigCommands& c, Rig& r) { c.tune(r); }); });
                bar->add(tune_, 0, col++, button_w("Tune antenna"), button_h(), W_);
            }
        }

        scope_.create(this);
        scope_.paint = [this](Graphics& g, int w, int h) {
            const double t = u::mono_seconds();
            draw_scope(g, w, h);
            if (const char* slow = getenv("HAMLOG_SCOPE_MS")) Sleep(atoi(slow));   // tests: a slow computer
            GdiFlush();
            if (!now_.pts.empty()) timed(u::mono_seconds() - t);
        };
        scope_.click = [this](int x, int) { double f = scope_freq(x); if (f > 0) tune(f); };
        scope_.move = [this](int x, int) { hover_ = x; scope_.redraw(); };
        scope_.leave = [this]() { hover_ = -1; scope_.redraw(); };
        scope_.wheel = [this](int d, bool ctrl) {
            double step = ctrl ? 0.001 : u::starts(cur_mode_, "CW") ? 0.00001 : 0.0001;
            tune(mhz_ + (d > 0 ? step : -step));
        };
        scope_.cursor = LoadCursor(nullptr, IDC_CROSS);
        root.add(scope_.hwnd, 2, 0, S(700), S(120), NSEW);

        StrVec names = {"Receive"};
        pages_ = {'R'};
        auto page = [&](const Str& n, char p) { names.push_back(n); pages_.push_back(p); };
        if (can_tx_) { page("Transmit", 'T'); page("CW and tones", 'C'); }
        if (c_.scope) page("Scope", 'S');
        bool menu = false;
        for (auto& it : c_.items) menu |= it.tab == "U";
        if (menu) page("Settings", 'U');
        if (c_.mem_hi) page("Memories", 'E');
        page("Commands", 'X');
        tabs_ = tabs(names, [this](int i) { show_page(i); });
        root.add(tabs_, 3, 0, S(500), S(26), EW);
        for (char p : pages_) {
            Grid* g = root.add_grid(4, 0, NSEW);
            g->vgap = S(5);
            g->hgap = S(6);
            g->col_weight(0, 1);
            page_[p] = g;
            if (p == 'E') { build_memories(g); continue; }
            if (p == 'X') { build_commands(g); continue; }
            int row = 0;
            if (p == 'C' && c_.has_cw) {
                Grid* b = g->add_grid(row++, 0, EW);
                b->hgap = S(6);
                b->col_weight(1, 1);
                b->add(label("CW text"), 0, 0, text_w("CW text"), line_h(), W_);
                cw_ = edit();
                b->add(cw_, 0, 1, S(300), eh, EW);
                cw_send_ = button("Send", [this]() { send_cw(); });
                b->add(cw_send_, 0, 2, button_w("Send"), button_h());
                b->add(button("Stop", [this]() { link_->halt = true; link_->cv.notify_all(); }), 0, 3, button_w("Stop"), button_h());
            }
            if (p == 'U') {
                Grid* b = g->add_grid(row++, 0, W_);
                b->hgap = S(6);
                StrVec groups = {"All"};
                for (auto& it : c_.items) if (it.tab == "U" && std::find(groups.begin(), groups.end(), it.group) == groups.end()) groups.push_back(it.group);
                b->add(label("Section"), 0, 0, text_w("Section"), line_h(), W_);
                section_ = combo(groups, false, "All", [this]() { filter_menu(); });
                b->add(section_, 0, 1, edit_w(26), eh);
                b->add(label("Find"), 0, 2, text_w("Find"), line_h(), W_);
                find_ = edit();
                b->add(find_, 0, 3, edit_w(24), eh);
                on_command(find_, [this](int code) { if (code == EN_CHANGE) filter_menu(); });
                Str t = "These are the radio's own settings: a change here is a change on the radio.";
                b->add(label(t, f_small), 0, 4, text_w(t, f_small), line_h(f_small), W_);
            }
            Panel& pn = panel_[p];
            pn.create(this, &c_, &st_);
            pn.headings = p == 'U';
            for (size_t i = 0; i < c_.items.size(); i++) if (c_.items[i].tab[0] == p) pn.items.push_back((int)i);
            pn.set = [this](int i, const RigValue& v) { set_item(i, v); };
            pn.say = [this](const Str& s) { status(s); };
            g->add(pn.box.hwnd, row, 0, S(700), S(170), NSEW);
            g->row_weight(row, 1);
        }
        root.row_weight(4, 3);
        status_ = label("Asking the radio...");
        root.add(status_, 5, 0, S(500), line_h(), EW);
        build_menu();
        on_menu(300, [this]() { type_freq(); });

        on_close = [this]() {
            auto t = link_->now_doing();
            if (t && t->loading && !ask(this, "The file is not completely loaded into the radio yet.\n\nClose this window and stop loading?")) return false;
            finish();
            return true;
        };
        on_destroy = [this]() { finish(); if (g_win == this) g_win = nullptr; };
        destroy_later();
        show();
        show_page(0);
        if (c_.scope) scope_ticked(false); else scope_size(false);
        allow_ticked();
        link_->get = [app]() { return app->rig_now(); };
        if (kind == "flrig") link_->put("", [l = link_](Rig& r) {
            Str m = r.raw("rig.get_modes");
            ui::post([m]() { if (g_win) set_combo_values(g_win->mode_, u::split(m, ',', true)); });
        });
        std::thread([l = link_]() {
            try { work(l); }
            catch (std::exception& e) { News n; n.text = Str("Rig Control stopped: ") + e.what() + ". Close and open this window."; tell(l, n); }
            l->done = true;
        }).detach();
        set_timer(50, [this]() { tick(); });
    }
    void finish() {   // the radio back to receive, its scope as it was
        if (finished_) return;
        finished_ = true;
        link_->stop = true;
        link_->cv.notify_all();
        double t = u::mono_seconds();
        while (!link_->done && u::mono_seconds() - t < 5) Sleep(10);
    }
    void receive_now() {   // before the connection closes
        if (link_->deadline <= 0) return;
        link_->halt = true;
        link_->cv.notify_all();
        double t = u::mono_seconds();
        while (link_->deadline > 0 && u::mono_seconds() - t < 3) Sleep(10);
    }
    void heard(const std::shared_ptr<Link>& l, const News& n);
    const RigCommands& commands() const { return c_; }
    bool working() { return link_->deadline > 0 || link_->now_doing(); }

private:
    App* app_;
    std::shared_ptr<Link> link_;
    RigCommands& c_;
    std::vector<Panel::State> st_;
    std::map<char, Panel> panel_;
    std::map<char, Grid*> page_;
    std::vector<char> pages_;
    PaintBox freq_, meters_, scope_;
    HWND band_ = nullptr, mode_ = nullptr, filter_ = nullptr, filter_lbl_ = nullptr, scope_on_ = nullptr, allow_ = nullptr, ptt_ = nullptr, tune_ = nullptr, tabs_ = nullptr, status_ = nullptr;
    HWND cw_ = nullptr, cw_send_ = nullptr, section_ = nullptr, find_ = nullptr, group_ = nullptr, cmd_edit_ = nullptr, cmd_log_ = nullptr;
    ListView mem_;
    std::map<int, RigMemory> mems_;
    bool can_tx_ = true, finished_ = false, connected_ = false, tx_ = false;
    Str backup_;                                  // the file with the state before the last loading
    double mhz_ = 0, other_ = 0, hold_ = 0, fhold_ = 0, say_until_ = 0;
    Str cur_mode_;
    int cur_filter_ = 0;
    std::vector<std::pair<RectF, int>> digits_;   // where each digit of the frequency is, and its power of ten (Hz)
    // the scope: the newest sweep and, below it, those before
    Sweep now_;
    std::deque<Sweep> fall_;
    std::vector<DWORD> pic_;
    HMENU scope_menu_ = nullptr;
    int speed_id_[4]{}, fall_id_ = 0;
    int own_speed_ = 1;                           // what Automatic has come to: 1 full, 2 medium, 3 slow
    double took_ = 0, drawn_ = 0;                 // seconds for one picture, on average; when the last was drawn
    bool stale_ = false;
    int seen_ = 0, hover_ = -1;

    void status(const Str& s, double secs = 6) { set_text(status_, s); say_until_ = u::mono_seconds() + secs; }
    bool on_air() const { return tx_ || link_->deadline > 0; }

    // ------------------------------------------------ building
    void build_menu() {
        HMENU bar = CreateMenu(), r = CreatePopupMenu();
        int id = 310;
        auto item = [&](HMENU m, const Str& t, std::function<void()> fn) { AppendMenuW(m, MF_STRING, id, u::W(t).c_str()); on_menu(id++, fn); };
        auto sep = [](HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); };
        auto send = [this](const Str& what, std::function<void(RigCommands&, Rig&)> fn) {
            return [this, what, fn]() { link_->put("", [l = link_, fn](Rig& rg) { fn(l->cmds, rg); }); status(what); };
        };
        item(r, "Type a frequency...", [this]() { type_freq(); });
        for (auto& [w, t] : std::vector<std::pair<Str, Str>>{{"A", "VFO A"}, {"B", "VFO B"}, {"A=B", "Copy this VFO to the other"}, {"A/B", "Swap the VFOs"}})
            if (c_.has_vfo(w)) item(r, t, send(t, [w = w](RigCommands& c, Rig& rg) { c.vfo(rg, w); }));
        if (c_.kind == "icom" || c_.kind == "kenwood" || c_.kind == "yaesu") {
            sep(r);
            auto raw = [&](const Str& t, Str icom, Str ascii) {
                item(r, t, send(t, [icom, ascii](RigCommands& c, Rig& rg) { if (c.kind == "icom") rg.raw(icom); else rg.raw(ascii, false); }));
            };
            raw("Start scanning", "\x0E\x01", "SC1;");
            raw("Stop scanning", Str("\x0E\0", 2), "SC0;");
            if (c_.kind == "icom") raw("Say the frequency and mode", Str("\x13\0", 2), "");
        }
        sep(r);
        item(r, "Ask the radio again what it knows", [this]() { link_->again = true; status("Asking the radio..."); });
        if (c_.kind == "icom" || c_.kind == "kenwood" || c_.kind == "yaesu") item(r, "Turn the radio off...", [this]() {
            if (!ask(this, "Turn the radio off?\n\nIt is turned on again at the radio.")) return;
            link_->halt = true;
            link_->put("", [l = link_](Rig& rg) { l->cmds.power_off(rg); });
        });
        item(r, "Close", [this]() { PostMessageW(hwnd, WM_CLOSE, 0, 0); });
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)r, L"Radio");
        if (c_.kind != "yaesu5") {
            HMENU f = CreatePopupMenu();
            item(f, "Save the radio's settings to a file...", [this]() { save_radio(); });
            item(f, "Load settings from a file...", [this]() { load_radio(); });
            sep(f);
            item(f, "Stop saving or loading", [this]() { stop_task(); });
            item(f, "Open the folder with the files", []() { u::make_dirs(files_dir()); u::open_shell(files_dir()); });
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)f, L"Settings files");
        }
        if (c_.scope) {
            scope_menu_ = CreatePopupMenu();
            const char* names[] = {"Speed: automatic", "Speed: full", "Speed: medium, 5 pictures a second", "Speed: slow, 2 pictures a second"};
            for (int k = 0; k < 4; k++) { speed_id_[k] = id; item(scope_menu_, names[k], [this, k]() { keep("rigctl_scope_speed", std::to_string(k)); own_speed_ = 1; took_ = 0; scope_checks(); }); }
            sep(scope_menu_);
            fall_id_ = id;
            item(scope_menu_, "Show the waterfall", [this]() { keep("rigctl_waterfall", waterfall() ? "0" : "1"); scope_checks(); scope_.redraw(); });
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)scope_menu_, L"Scope");
            scope_checks();
        }
        if (can_tx_) {
            HMENU t = CreatePopupMenu();
            if (c_.kind == "icom" && c_.scope) {
                for (int k = 1; k <= 8; k++) item(t, u::fmt("Voice memory T%d", k), [this, k]() {
                    transmit(u::fmt("Voice memory T%d", k), [k](RigCommands&, Rig& rg) { rg.raw(Str("\x28\0", 2) + (char)k); });
                });
                sep(t);
            }
            item(t, "Stop transmitting", [this]() { ptt(false); });
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)t, L"Transmit");
        }
        if (c_.mem_hi) {
            HMENU m = CreatePopupMenu();
            item(m, "Read them from the radio", [this]() { read_memories(); });
            item(m, "Use the selected one", [this]() { recall(); });
            if (c_.mem_write) {
                sep(m);
                item(m, "Write or change the selected one...", [this]() { edit_memory(); });
                item(m, "Clear the selected one...", [this]() { clear_memory(); });
            }
            AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"Memories");
        }
        SetMenu(hwnd, bar);
    }
    void build_memories(Grid* g) {
        Grid* b = g->add_grid(0, 0, W_);
        b->hgap = S(6);
        int col = 0;
        if (c_.mem_groups) {
            StrVec v;
            int first = u::contains(c_.model, "9700") ? 1 : 0;
            for (int i = 0; i < c_.mem_groups; i++) v.push_back(std::to_string(i + first));
            b->add(label("Group"), 0, col++, text_w("Group"), line_h(), W_);
            group_ = combo(v, false, v[0], [this]() { read_memories(); });
            b->add(group_, 0, col++, edit_w(6), edit_h());
        }
        b->add(button("Read", [this]() { read_memories(); }), 0, col++, button_w("Read"), button_h());
        b->add(button("Use", [this]() { recall(); }), 0, col++, button_w("Use"), button_h());
        Str t = c_.mem_write ? "Double-click a memory to use it. Writing and clearing are in the Memories menu." : "Double-click a memory to use it. Memories of this radio are changed on the radio.";
        b->add(label(t, f_small), 0, col++, text_w(t, f_small), line_h(f_small), W_);
        mem_.attach(this, listview(LVS_SINGLESEL));
        mem_.columns({"Memory", "Name", "Frequency", "Mode", "Filter", "Split"}, {70, 200, 110, 80, 70, 60});
        mem_.sortable = false;
        mem_.on_dblclick = [this]() { recall(); };
        g->add(mem_.hwnd, 1, 0, S(700), S(140), NSEW);
        g->row_weight(1, 1);
    }
    void build_commands(Grid* g) {
        Str t = c_.kind == "icom" ? "In hex, without the addresses: 14 0A asks for the RF power, 14 0A 01 28 sets it. See the radio's CI-V reference guide."
              : c_.kind == "yaesu5" ? "Five bytes in hex, the command number last: 00 00 00 00 03 asks for the frequency."
              : c_.kind == "rigctld" ? "As rigctld takes them: f asks for the frequency, F 14250000 sets it, l AF asks for a level."
              : c_.kind == "flrig" ? "A flrig method (rig.get_vfo), or a command in the radio's own form, which flrig passes on."
              : "As in the radio's CAT manual: PC; asks for the power, PC050; sets it.";
        g->add(label(t, f_small), 0, 0, text_w(t, f_small), line_h(f_small), EW);
        Grid* b = g->add_grid(1, 0, EW);
        b->hgap = S(6);
        b->col_weight(0, 1);
        cmd_edit_ = edit("", 0, f_mono);
        b->add(cmd_edit_, 0, 0, S(300), edit_h(f_mono), EW);
        b->add(button("Send", [this]() { send_typed(); }), 0, 1, button_w("Send"), button_h());
        cmd_log_ = memo("", true, f_mono);
        g->add(cmd_log_, 2, 0, S(500), S(110), NSEW);
        g->row_weight(2, 1);
        on_enter = [this]() {
            if (GetFocus() == cmd_edit_) send_typed();
            else if (cw_ && GetFocus() == cw_) send_cw();
        };
    }
    void show_page(int i) {
        char p = pages_[i];
        for (auto& [k, g] : page_) if (k != p) g->show(false);
        page_[p]->show(true);
        if (p == 'U') link_->menu = true;
        if (p == 'E' && mems_.empty() && connected_) read_memories();
        relayout();
    }
    void filter_menu() {
        Str g = combo_text(section_), f = u::lower(u::trim(text(find_)));
        Panel& p = panel_['U'];
        p.items.clear();
        for (size_t i = 0; i < c_.items.size(); i++) {
            auto& it = c_.items[i];
            if (it.tab == "U" && (g == "All" || it.group == g) && (f.empty() || u::contains(u::lower(it.group + " " + it.name), f))) p.items.push_back((int)i);
        }
        p.empty = f.empty() ? "Asking the radio..." : "Nothing found.";
        p.scroll(0);
    }
    void scope_size(bool on) {
        for (auto& it : root.items) if (it.hwnd == scope_.hwnd) it.ph = on ? S(120) : 0;
        root.row_weight(2, on ? 4 : 0);
        ShowWindow(scope_.hwnd, on ? SW_SHOW : SW_HIDE);
        relayout();
    }
    void keep(const Str& k, const Str& v) { app_->settings[k] = v; app_->log->set_settings({{k, v}}); }
    bool waterfall() const { return u::get(app_->settings, "rigctl_waterfall", "1") == "1"; }
    int speed() const { return (int)std::clamp<long long>(u::to_int(u::get(app_->settings, "rigctl_scope_speed", "0")).value_or(0), 0, 3); }   // 0 automatic
    double scope_gap() const { int k = speed() ? speed() : own_speed_; return k == 3 ? 0.5 : k == 2 ? 0.2 : 0; }
    void scope_checks() {
        const char* now[] = {"", "", ", now medium", ", now slow"};
        ModifyMenuW(scope_menu_, speed_id_[0], MF_BYCOMMAND | MF_STRING, speed_id_[0], u::W(Str("Speed: automatic") + (speed() ? "" : now[own_speed_])).c_str());
        CheckMenuRadioItem(scope_menu_, speed_id_[0], speed_id_[3], speed_id_[speed()], MF_BYCOMMAND);
        CheckMenuItem(scope_menu_, fall_id_, MF_BYCOMMAND | (waterfall() ? MF_CHECKED : MF_UNCHECKED));
    }
    void timed(double secs) {   // Automatic: less often when a picture takes this computer long, back when it does not
        took_ = took_ ? took_ * 0.9 + secs * 0.1 : secs;
        if (speed()) return;
        int k = own_speed_;
        if (took_ > 0.060) k = 3;
        else if (took_ > 0.015) k = took_ > 0.040 ? std::max(k, 2) : 2;
        else if (took_ < 0.009) k = 1;
        if (k != own_speed_) { own_speed_ = k; scope_checks(); }
    }
    void scope_ticked(bool save) {
        bool on = checked(scope_on_);
        link_->scope = on;
        if (save) {
            app_->settings["rigctl_scope"] = on ? "1" : "0";
            app_->log->set_settings({{"rigctl_scope", on ? "1" : "0"}});
        }
        scope_size(on);
    }

    // ------------------------------------------------ to the radio
    void set_item(int i, const RigValue& v) {
        RigValue x = v;
        link_->put("#" + std::to_string(i), [l = link_, i, x, k = ++st_[i].change](Rig& r) {
            l->written[i] = k;
            const RigItem& it = l->cmds.items[i];
            if (it.name == "Antenna tuner" && ((l->cmds.kind == "kenwood" && x.n == 111) || (l->cmds.kind != "kenwood" && x.n == 2))) {
                if (!l->allow) throw CatError("tick Allow transmit first");   // tuning transmits
                l->deadline = u::mono_seconds() + tx_limit();
            }
            std::optional<RigValue> was;
            if (l->cmds.kind != "icom" || it.enc == "ant" || it.enc == "tone") was = l->cmds.read(r, it);
            l->cmds.write(r, it, x, was);
        });
    }
    void tune(double mhz) {
        if (mhz <= 0) return;
        mhz_ = std::round(mhz * 1e6) / 1e6;
        fhold_ = u::mono_seconds() + 1;
        link_->put("freq", [f = mhz_](Rig& r) { r.set_freq(f); });
        freq_.redraw();
        if (IsWindowVisible(scope_.hwnd)) scope_.redraw();
    }
    void type_freq() {
        auto t = ask_text(this, "Frequency", "Frequency, in MHz or kHz:", u::fmt("%.6f", mhz_), "14.250 or 14250");
        if (!t) return;
        auto x = u::to_double(u::replace_all(u::trim(*t), ",", "."));
        if (!x || *x <= 0) { warn(this, "Write a frequency such as 14.250 or 14250."); return; }
        tune(*x > 1e6 ? *x / 1e6 : *x > 3000 || (*x >= 1800 && *x <= 3000) ? *x / 1000 : *x);
    }
    void mode_picked() {
        Str m = combo_text(mode_);
        int f = filter_ ? (int)SendMessageW(filter_, CB_GETCURSEL, 0, 0) + 1 : 0;
        if (m.empty()) return;
        hold_ = u::mono_seconds() + 1.5;
        link_->put("mode", [l = link_, m, f](Rig& r) { l->cmds.set_mode(r, m, f); });
    }
    void allow_ticked() {
        bool on = allow_ && checked(allow_);
        link_->allow = on;
        if (!on && link_->deadline > 0) { link_->halt = true; link_->cv.notify_all(); }
        for (HWND h : {ptt_, tune_, cw_send_}) if (h) ui::enable(h, on);
    }
    void transmit(const Str& what, std::function<void(RigCommands&, Rig&)> fn) {
        if (!link_->allow) { status("Tick Allow transmit first."); return; }
        if (link_->now_doing()) { status("Not while settings are saved or loaded: see the Settings files menu."); return; }
        if (keyer_sending()) { status("Voice Key or the CW Keyer is sending. Stop it there first."); return; }
        link_->put("", [l = link_, fn](Rig& r) {
            if (!l->allow) return;
            l->deadline = u::mono_seconds() + tx_limit();
            fn(l->cmds, r);
        });
        status(what + ".");
    }
    void ptt(bool on) {
        if (on) { transmit("Transmitting", [](RigCommands& c, Rig& r) { c.ptt(r, true); }); return; }
        if (link_->deadline > 0) link_->halt = true;
        else link_->put("", [l = link_](Rig& r) { l->cmds.ptt(r, false); });
        link_->cv.notify_all();
        status("Receiving.");
    }
    void send_cw() {
        Str t = u::trim(text(cw_));
        if (t.empty()) return;
        transmit("Sending " + t, [t](RigCommands& c, Rig& r) { c.send_cw(r, t); });
    }
    void send_typed() {
        Str t = u::trim(text(cmd_edit_));
        if (t.empty()) return;
        try {
            if (c_.transmits(t) && !link_->allow) { status("This command transmits: tick Allow transmit first."); return; }
            if (c_.transmits(t) && link_->now_doing()) { status("Not while settings are saved or loaded."); return; }
        } catch (std::exception& e) { status(e.what()); return; }
        link_->put("", [l = link_, t](Rig& r) {
            Str a;
            if (l->cmds.transmits(t)) { if (!l->allow) return; l->deadline = u::mono_seconds() + tx_limit(); }
            try { a = l->cmds.typed(r, t); } catch (std::exception& e) { a = Str("refused: ") + e.what(); }
            ui::post([t, a]() { if (g_win) g_win->log_line("> " + t + "\r\n  " + u::replace_all(a, "\n", "\r\n  ")); });
        });
        SendMessageW(cmd_edit_, EM_SETSEL, 0, -1);
    }
    void log_line(const Str& s) {
        int n = GetWindowTextLengthW(cmd_log_);
        if (n > 30000) { set_text(cmd_log_, ""); n = 0; }
        SendMessageW(cmd_log_, EM_SETSEL, n, n);
        SendMessageW(cmd_log_, EM_REPLACESEL, FALSE, (LPARAM)u::W((n ? "\r\n" : "") + s).c_str());
    }

    // ------------------------------------------------ memories
    int group() const { return group_ ? (int)u::to_int(combo_text(group_)).value_or(0) : 0; }
    void read_memories() {
        mems_.clear();
        mem_.set_rows({});
        std::lock_guard<std::mutex> g(link_->mx);
        link_->mem_group = group();
        link_->mem_next = c_.mem_lo;
        link_->mem_end = c_.mem_hi;
        status("Reading the memories...", 60);
    }
    void show_memories() {
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        for (auto& [ch, m] : mems_) {
            rows.push_back(m.empty ? StrVec{c_.memory_name(ch), "(empty)", "", "", "", ""}
                                   : StrVec{c_.memory_name(ch), m.name, u::fmt("%.6f", m.mhz), m.mode + (m.data ? "-D" : ""), m.filter, m.split ? "Yes" : ""});
            ids.push_back(ch);
        }
        auto sel = mem_.selected_ids();
        int top = ListView_GetTopIndex(mem_.hwnd);
        mem_.set_rows(rows, ids);
        if (!sel.empty()) mem_.select_ids({sel[0]});
        else if (top > 0 && top < (int)rows.size()) ListView_EnsureVisible(mem_.hwnd, top, FALSE);
    }
    const RigMemory* picked() {
        auto s = mem_.selected_ids();
        if (s.empty() || !mems_.count((int)s[0])) { status("Select a memory first."); return nullptr; }
        return &mems_[(int)s[0]];
    }
    void recall() {
        const RigMemory* m = picked();
        if (!m) return;
        if (m->empty) { status("This memory is empty."); return; }
        RigMemory x = *m;
        link_->put("", [l = link_, x](Rig& r) {
            r.set_freq(x.mhz);
            if (!x.mode.empty()) l->cmds.set_mode(r, x.mode + (x.data ? "-D" : ""), x.filter.empty() ? 0 : x.filter.back() - '0');
        });
        status("Memory " + c_.memory_name(x.ch) + " is in use.");
    }
    void edit_memory() {
        const RigMemory* p = picked();
        if (!p) return;
        RigMemory was = *p, m = was;
        Window w;
        w.create("Memory " + c_.memory_name(m.ch), 420, 190, this, false, true);
        w.root.margin = S(12);
        w.root.vgap = S(6);
        w.root.hgap = S(8);
        if (m.empty) { m.mhz = mhz_; m.mode = cur_mode_; m.filter = "FIL" + std::to_string(std::max(1, cur_filter_)); }
        int row = 0;
        auto put = [&](const Str& n, HWND h, int cw) { w.root.add(w.label(n), row, 0, text_w("Frequency (MHz)") + S(6), line_h(), W_); w.root.add(h, row++, 1, cw, edit_h(), W_); return h; };
        HWND f = put("Frequency (MHz)", w.edit(u::fmt("%.6f", m.mhz)), edit_w(16));
        HWND md = put("Mode", w.combo(c_.modes, false, m.mode + (m.data ? "-D" : "")), edit_w(14));
        HWND fl = put("Filter", w.combo({"FIL1", "FIL2", "FIL3"}, false, m.filter), edit_w(10));
        HWND nm = put("Name", w.edit(m.name), edit_w(22));
        size_t max = u::contains(c_.model, "7300MKII") || u::contains(c_.model, "705") || u::contains(c_.model, "9700") || u::contains(c_.model, "905") ? 16 : 10;
        SendMessageW(nm, EM_SETLIMITTEXT, max, 0);
        Grid* b = w.root.add_grid(row, 0, E_, 2);
        b->hgap = S(6);
        bool ok = false;
        auto done = [&]() {
            auto x = u::to_double(u::replace_all(u::trim(text(f)), ",", "."));
            if (!x || *x < 0.03 || *x > 11000) { warn(&w, "Write the frequency in MHz, such as 14.250."); return; }
            Str mode = combo_text(md);
            if (mode.empty()) { warn(&w, "Choose a mode."); return; }
            m.mhz = *x;
            m.data = u::ends(mode, "-D");
            m.mode = m.data ? mode.substr(0, mode.size() - 2) : mode;
            m.filter = combo_text(fl);
            m.name = u::trim(text(nm));
            for (unsigned char ch : m.name) if (ch < 32 || ch > 126) { warn(&w, "The name can only have plain letters, digits and signs."); return; }
            if (!was.empty && !ask(&w, "Memory " + c_.memory_name(m.ch) + " holds " + (was.name.empty() ? "" : was.name + ", ") + u::fmt("%.6f MHz ", was.mhz) + was.mode + ".\n\nReplace it?")) return;
            ok = true;
            w.close(1);
        };
        b->add(w.button("Write to the radio", done), 0, 0, button_w("Write to the radio"), button_h());
        b->add(w.button("Cancel", [&]() { w.close(0); }), 0, 1, S(90), button_h());
        w.on_enter = done;
        w.center_on(this);
        w.run_modal();
        if (!ok) return;
        int g = group();
        link_->put("", [l = link_, g, m, was](Rig& r) { l->cmds.write_memory(r, g, m, was); reread(l, r, g, m.ch); });
        status("Writing memory " + c_.memory_name(m.ch) + ".");
    }
    void clear_memory() {
        const RigMemory* p = picked();
        if (!p) return;
        if (p->empty) { status("This memory is already empty."); return; }
        if (!ask(this, "Clear memory " + c_.memory_name(p->ch) + (p->name.empty() ? "" : " (" + p->name + ")") + u::fmt(", %.6f MHz?\n\nThis cannot be undone.", p->mhz))) return;
        int g = group(), ch = p->ch;
        link_->put("", [l = link_, g, ch](Rig& r) { l->cmds.clear_memory(r, g, ch); reread(l, r, g, ch); });
        status("Clearing memory " + c_.memory_name(ch) + ".");
    }
    static void reread(const std::shared_ptr<Link>& l, Rig& r, int g, int ch) {
        if (auto m = l->cmds.read_memory(r, g, ch)) ui::post([x = *m]() { if (g_win) { g_win->mems_[x.ch] = x; g_win->show_memories(); } });
    }

    // ------------------------------------------------ the settings in a file
    static Str files_dir() { return u::path_join(u::app_dir(), "Radio Settings"); }
    static constexpr const char* FILTER = "OpenLogBook radio settings|*.olbrig|All files|*.*";
    Str file_name(const Str& before, const char* when) const {
        Str n;
        for (char c : c_.model) n += strchr("\\/:*?\"<>|", c) ? '-' : c;
        return before + n + " " + u::strftime_dt(u::local_now(), when) + ".olbrig";
    }
    bool ready() {
        if (!connected_) { warn(this, "The radio is not connected."); return false; }
        if (link_->now_doing()) { warn(this, "Settings are being saved or loaded already."); return false; }
        if (on_air() || keyer_sending()) { warn(this, "The radio is transmitting. Stop that first."); return false; }
        return true;
    }
    void start(const std::shared_ptr<Task>& t) {
        { std::lock_guard<std::mutex> g(link_->mx); link_->task = t; }
        link_->cv.notify_all();
    }
    void stop_task() {
        auto t = link_->now_doing();
        if (!t) { status("Nothing is being saved or loaded."); return; }
        link_->end_task(t);
        if (t->loading) info(this, u::fmt("Loading was stopped: %d of %d were sent to the radio.\n\nThe settings from before are in:\n", t->at.load(), t->total.load()) + backup_);
        else status("Stopped. Nothing was changed.");
    }
    // Everything the radio tells; then done, in the window, with how many gave no answer.
    void read_all(const Str& what, std::function<void(const RigSnapshot&, int)> done) {
        struct Run { RigSnapshot s; size_t i = 0; int g = 0, ch = 0, tries = 0, lost = 0; bool begun = false; };
        auto k = std::make_shared<Run>();
        auto t = std::make_shared<Task>();
        t->what = what;
        k->s.kind = c_.kind;
        k->s.model = c_.model;
        k->s.saved = u::strftime_dt(u::local_now(), "%Y-%m-%d %H:%M");
        k->s.mhz = mhz_;
        k->s.mode = cur_mode_;
        k->ch = c_.mem_lo;
        std::set<int> known;
        for (size_t i = 0; i < st_.size(); i++) if (st_[i].known) known.insert((int)i);
        const int groups = c_.mem_hi ? std::max(1, c_.mem_groups) : 0;
        int n = groups * (c_.mem_hi - c_.mem_lo + 1);
        for (auto& it : c_.items) n += rig_file_keeps(it);
        t->total = n;
        t->step = [l = link_, k, known, groups, done, tp = t.get()](Rig& r) {
            const RigCommands& c = l->cmds;
            if (!k->begun) { k->s.id = rig_identity(c, r); k->begun = true; return Task::MORE; }
            auto& s = k->s;
            while (k->i < c.items.size()) {
                const RigItem& it = c.items[k->i];
                bool twice = false;   // some radios have the same thing under two commands: the first that answers counts
                for (auto& [j, v] : s.vals) twice |= c.items[j].tab == it.tab && c.items[j].name == it.name && c.items[j].group == it.group;
                if (!rig_file_keeps(it) || twice) { if (twice) tp->at++; k->i++; continue; }
                try { if (auto v = c.read(r, it)) s.vals[(int)k->i] = *v; }
                catch (std::exception&) {
                    if (++k->tries < 3) return Task::PAUSE;
                    if (known.count((int)k->i)) k->lost++;
                }
                k->tries = 0;
                k->i++;
                tp->at++;
                return Task::MORE;
            }
            if (k->g < groups) {
                try { if (auto m = c.read_memory(r, k->g, k->ch)) s.mems[{k->g, k->ch}] = *m; }
                catch (std::exception&) {
                    if (++k->tries < 3) return Task::PAUSE;
                    k->lost++;
                }
                k->tries = 0;
                tp->at++;
                if (++k->ch > c.mem_hi) { k->ch = c.mem_lo; k->g++; }
                return Task::MORE;
            }
            ui::post([l, k, done]() { if (g_win && g_win->link_ == l && !g_win->finished_) done(k->s, k->lost); });
            return Task::DONE;
        };
        start(t);
    }
    static Str counted(const RigSnapshot& s) {
        int full = 0;
        for (auto& [k, m] : s.mems) full += !m.empty;
        return std::to_string(s.vals.size()) + " settings" + (s.mems.empty() ? "" : u::fmt(" and %d memories", full));
    }
    static Str lost_note(int n) { return n ? u::fmt("\n\nThe radio gave no answer for %d of them: those are not included.", n) : ""; }
    void save_radio() {
        if (!ready()) return;
        u::make_dirs(files_dir());
        auto l = link_;
        Str path = save_file(this, "Save the radio's settings", FILTER, ".olbrig", file_name("", "%Y-%m-%d"), files_dir());
        if (path.empty() || !g_win || g_win->link_ != l) return;
        read_all("Reading the radio for the file", [this, path](const RigSnapshot& s, int lost) {
            if (s.vals.empty()) { error(this, "The radio told none of its settings, so no file was made."); return; }
            if (!u::write_file(path + ".new", rig_file_write(c_, s)) || !MoveFileExW(u::W(path + ".new").c_str(), u::W(path).c_str(), MOVEFILE_REPLACE_EXISTING)) {
                u::remove_file(path + ".new");
                error(this, "The file could not be written:\n" + path);
                return;
            }
            status("Saved.");
            info(this, "Saved " + counted(s) + " to:\n" + path + lost_note(lost));
        });
    }
    void load_radio() {
        if (!ready()) return;
        auto l = link_;
        Str path = open_file(this, "Load settings into the radio", FILTER, u::dir_exists(files_dir()) ? files_dir() : "");
        if (path.empty() || !g_win || g_win->link_ != l) return;
        Str text;
        RigSnapshot file;
        if (!u::read_file(path, text)) { error(this, "The file could not be read:\n" + path); return; }
        try { file = rig_file_read(c_, text); }
        catch (std::exception& e) { error(this, Str(e.what()) + ".\n\nNothing was changed."); return; }
        read_all("Comparing the radio with the file", [this, file](const RigSnapshot& now, int) {
            if (!file.id.empty() && !now.id.empty() && file.id != now.id) { error(this, "This file is from another radio: it called itself " + file.id + ", and this one " + now.id + ".\n\nNothing was changed."); return; }
            compare(file, now);
        });
    }
    void compare(const RigSnapshot& file, const RigSnapshot& now) {
        RigDiff d = rig_file_diff(c_, file, now);
        Str also;
        if (d.locked) also += d.locked == 1 ? Str("1 connection setting differs. It is not loaded, because that could cut the connection. ") : u::fmt("%d connection settings differ. They are not loaded, because that could cut the connection. ", d.locked);
        if (d.absent) also += u::fmt("%d %s in the file cannot be loaded now. ", d.absent, d.absent == 1 ? "value" : "values");
        if (d.mems_fixed) also += u::fmt("%d memories differ, but memories of this radio are changed on the radio. ", d.mems_fixed);
        auto& ch = d.changes;
        if (ch.empty()) { status("Nothing to load."); info(this, "The radio already has everything that can be loaded from this file." + (also.empty() ? "" : "\n\n" + u::trim(also))); return; }
        auto l = link_;
        Window w;
        w.create("What differs - " + c_.model, 1090, 560, this, true, true, 640, 360);
        w.root.margin = S(10);
        w.root.vgap = S(6);
        w.root.col_weight(0, 1);
        auto at = [](const RigSnapshot& s) { return freq_text(s.mhz) + " " + freq_unit() + " " + s.mode; };
        w.root.add(w.label("Saved " + fmt_stamp(file.saved) + " on " + at(file) + ". The radio is on " + at(now) + "."), 0, 0, S(600), line_h(), EW);
        w.root.add(w.label("Only what has an x is loaded. Click the x or press the space bar to change it."), 1, 0, S(600), line_h(), EW);
        ListView lv;
        lv.attach(&w, w.listview());
        lv.columns({"Load", "Section", "Setting", "Radio now", "In the file", "Note"}, {48, 170, 190, 215, 215, 205});
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        for (size_t i = 0; i < ch.size(); i++) { rows.push_back({ch[i].on ? "[x]" : "[  ]", ch[i].section, ch[i].name, ch[i].now, ch[i].file, ch[i].note}); ids.push_back((long long)i); }
        lv.set_rows(rows, ids);
        w.root.add(lv.hwnd, 2, 0, S(600), S(200), NSEW);
        w.root.row_weight(2, 1);
        if (!also.empty()) w.root.add(w.label(u::trim(also), f_small), 3, 0, S(600), line_h(f_small), EW);
        Grid* b = w.root.add_grid(4, 0, E_);
        b->hgap = S(6);
        bool ok = false;
        HWND go = nullptr;
        auto ticked = [&]() { int n = 0; for (auto& c : ch) n += c.on; return n; };
        auto count = [&]() { int n = ticked(); set_text(go, u::fmt("Load %d", n)); ui::enable(go, n > 0); };
        auto set = [&](int row, bool on) { if (row < 0 || row >= lv.count()) return; ch[(size_t)lv.id(row)].on = on; lv.set_cell(row, 0, on ? "[x]" : "[  ]"); };
        auto flip = [&]() { auto s = lv.selected(); if (s.empty()) return; bool on = !ch[(size_t)lv.id(s[0])].on; for (int r : s) set(r, on); count(); };
        lv.on_click = [&](int row) { if (lv.click_pt.x < S(48)) { set(row, !ch[(size_t)lv.id(row)].on); count(); } };
        lv.on_dblclick = [&]() { if (lv.click_pt.x >= S(48)) flip(); };
        lv.on_key = [&](int vk) { if (vk == VK_SPACE) flip(); };
        auto all = [&](bool on) { for (int i = 0; i < lv.count(); i++) set(i, on); count(); };
        b->add(w.button("All", [&]() { all(true); }), 0, 0, S(80), button_h());
        b->add(w.button("None", [&]() { all(false); }), 0, 1, S(80), button_h());
        go = w.button("Load", [&]() {
            int clear = 0;
            for (auto& c : ch) clear += c.on && c.item < 0 && c.m.empty;
            if (clear && !ask(&w, (clear == 1 ? Str("1 memory that has something in it now is empty in the file, and will be cleared.") : u::fmt("%d memories that have something in them now are empty in the file, and will be cleared.", clear)) + "\n\nGo on?")) return;
            ok = true;
            w.close(1);
        });
        b->add(go, 0, 2, button_w("Load 0000"), button_h());
        b->add(w.button("Cancel", [&]() { w.close(0); }), 0, 3, S(90), button_h());
        count();
        w.center_on(this);
        SetFocus(lv.hwnd);
        w.run_modal();
        if (!g_win || g_win->link_ != l || g_win->finished_) return;   // closed meanwhile
        if (!ok) { status("Nothing was changed."); return; }
        if (!ready()) return;
        u::make_dirs(files_dir());
        backup_ = u::path_join(files_dir(), file_name("Before loading ", "%Y-%m-%d %H%M%S"));
        if (!u::write_file(backup_, rig_file_write(c_, now))) { error(this, "The present settings could not be saved first, so nothing was loaded:\n" + backup_); return; }
        std::vector<RigChange> todo;
        for (auto& c : ch) if (c.on) todo.push_back(c);
        load(todo);
    }
    void load(const std::vector<RigChange>& todo) {
        struct Run { std::deque<std::pair<RigChange, bool>> q; int tries = 0; Loaded out; };   // the flag: refused once already
        auto k = std::make_shared<Run>();
        for (auto& c : todo) k->q.push_back({c, false});
        auto t = std::make_shared<Task>();
        t->what = "Loading into the radio";
        t->loading = true;
        t->total = (int)todo.size();
        t->step = [l = link_, k, tp = t.get()](Rig& r) {
            const RigCommands& c = l->cmds;
            if (k->q.empty()) {
                ui::post([l, k]() { if (g_win && g_win->link_ == l && !g_win->finished_) g_win->loaded(k->out); });
                return Task::DONE;
            }
            auto x = k->q.front();
            Str bad;
            try {
                if (x.first.item >= 0) {
                    const RigItem& it = c.items[x.first.item];
                    RigValue v = x.first.v;
                    std::optional<RigValue> was;
                    if (c.kind != "icom" || it.enc == "ant" || it.enc == "tone") was = c.read(r, it);
                    c.write(r, it, v, was);
                    auto got = c.read(r, it);
                    if (!got || c.show(it, *got) != c.show(it, v)) bad = got ? "the radio keeps " + c.show(it, *got) : Str("the radio refused it");
                } else {
                    if (x.first.m.empty) c.clear_memory(r, x.first.group, x.first.ch);
                    else c.restore_memory(r, x.first.group, x.first.ch, x.first.m.raw);
                    auto got = c.read_memory(r, x.first.group, x.first.ch);
                    if (!got || got->empty != x.first.m.empty || (!got->empty && got->raw != x.first.m.raw)) bad = "the radio keeps something else";
                }
            } catch (std::exception& e) {
                bad = u::contains(e.what(), "NG") ? "the radio refused it" : e.what();
                if (!u::contains(e.what(), "NG") && ++k->tries < 3) return Task::PAUSE;
            }
            k->tries = 0;
            k->q.pop_front();
            if (!bad.empty() && !x.second) { k->q.push_back({x.first, true}); return Task::MORE; }   // it may depend on one that comes later
            if (bad.empty()) k->out.done++;
            else k->out.failed.push_back(x.first.name + ": " + bad);
            tp->at++;
            return Task::MORE;
        };
        start(t);
    }
    void loaded(const Loaded& o) {
        link_->again = true;
        if (!mems_.empty()) read_memories();
        status("Loaded.");
        Str t = u::fmt("%d %s in the radio now.", o.done, o.done == 1 ? "change is" : "changes are");
        if (!o.failed.empty()) {
            t += u::fmt("\n\n%d could not be set:", (int)o.failed.size());
            for (size_t i = 0; i < o.failed.size() && i < 12; i++) t += "\n- " + o.failed[i];
            if (o.failed.size() > 12) t += "\n...";
        }
        t += "\n\nTo go back, load this file, saved just before:\n" + backup_;
        if (o.failed.empty()) info(this, t); else warn(this, t);
    }

    // ------------------------------------------------ painting
    int digit_at(int x) const { for (auto& [r, k] : digits_) if (x >= r.X && x < r.GetRight()) return k; return -1; }
    void spin(int d, int x = -1) {   // the digit at x, or under the mouse
        POINT p;
        GetCursorPos(&p);
        ScreenToClient(freq_.hwnd, &p);
        int k = digit_at(x >= 0 ? x : p.x);
        if (k < 0) k = 2;
        tune(mhz_ + d * std::pow(10.0, k - 6));
    }
    void draw_freq(Graphics& g, int w, int h) {
        bool air = on_air();
        g.Clear(air ? Color(255, 0x5a, 0x10, 0x10) : Color(255, 0x10, 0x1a, 0x24));
        Font big(L"Consolas", (REAL)S(46), FontStyleBold, UnitPixel), small(L"Segoe UI", (REAL)S(13), FontStyleRegular, UnitPixel), bold(L"Segoe UI", (REAL)S(13), FontStyleBold, UnitPixel);
        Color ink = connected_ ? Color(255, 0xe8, 0xf4, 0xff) : Color(255, 0x70, 0x78, 0x80);
        Str hz = u::fmt("%lld", (long long)std::llround(mhz_ * 1e6));
        while (hz.size() < 7) hz = "0" + hz;
        digits_.clear();
        float cw = S(27) * 1.0f, dot = S(11) * 1.0f, x = (float)S(10);
        for (size_t i = 0; i < hz.size(); i++) {
            int k = (int)(hz.size() - 1 - i);
            // wide boxes: a digit that does not fit is left out, and under Wine another, wider font stands in for Consolas
            draw_text(g, hz.substr(i, 1), big, ink, RectF(x - S(40), (REAL)-S(6), cw + S(80), (REAL)S(80)), StringAlignmentCenter);
            digits_.push_back({RectF(x, 0, cw, (REAL)h), k});
            x += cw;
            if (k == 6 || k == 3) { draw_text(g, ".", big, ink, RectF(x - S(40), (REAL)-S(6), dot + S(80), (REAL)S(80)), StringAlignmentCenter); x += dot; }
        }
        draw_text(g, "MHz", small, ink, RectF(x + S(4), (REAL)S(30), (REAL)S(50), (REAL)S(26)));
        Str line = !connected_ ? "Not connected" : cur_mode_ + (cur_filter_ > 0 ? "   FIL" + std::to_string(cur_filter_) : "") + (other_ > 0 ? u::fmt("   Other VFO %.6f", other_) : "");
        double left = link_->deadline;
        if (air) line = Str("ON THE AIR") + (left > 0 ? u::fmt("   stops in %d s", std::max(0, (int)std::ceil(left - u::mono_seconds()))) : "");
        draw_text(g, line, bold, ink, RectF((REAL)S(12), (REAL)S(66), (REAL)w - S(16), (REAL)S(26)));
    }
    void draw_meters(Graphics& g, int w, int h) {
        g.Clear(C(theme.bg));
        Font f(L"Segoe UI", (REAL)S(12), FontStyleRegular, UnitPixel);
        std::vector<int> ms;
        for (size_t i = 0; i < c_.items.size(); i++) if (c_.items[i].tab == "M" && st_[i].known) ms.push_back((int)i);
        int cols = std::max(1, w / S(200)), rh = S(25), k = 0, cw = w / cols;
        while (cols < 4 && (int)ms.size() > cols * (h / rh)) { cols++; cw = w / cols; }
        for (int i : ms) {
            const RigItem& it = c_.items[i];
            const auto& s = st_[i];
            float x = (float)(k % cols * cw), y = (float)(k / cols * rh);
            k++;
            bool live = s.now && connected_ && (tx_ ? it.name != "S" : it.name == "S" || u::starts(it.name, "S / ") || it.name == "Volts" || it.name == "Amps" || !it.choices.empty());
            draw_text(g, it.name, f, C(live ? INK : GREY), RectF(x + S(4), y, (REAL)S(it.choices.empty() ? 74 : 84), (REAL)rh));
            Str v = live ? c_.show(it, s.v) : "--";
            if (!it.choices.empty()) {
                bool on = live && s.v.n;
                SolidBrush b(on ? C(it.name == "Overload" || it.name == "Transmitting" ? RGB(0xd0, 0x30, 0x20) : RGB(0x2e, 0x8b, 0x40)) : C((theme.night ? RGB(0x60, 0x60, 0x60) : RGB(0xc4, 0xc4, 0xc4))));
                g.FillEllipse(&b, x + S(88), y + rh / 2.0f - S(5), (REAL)S(10), (REAL)S(10));
                draw_text(g, live ? (on ? "Yes" : "No") : "--", f, C(live ? INK : GREY), RectF(x + S(102), y, (REAL)S(40), (REAL)rh));
                continue;
            }
            RectF b(x + S(80), y + rh / 2.0f - S(5), (REAL)std::max(S(20), cw - S(80) - S(58)), (REAL)S(10));
            SolidBrush back(C(ui::paper(RGB(0xd8, 0xd8, 0xd8))));
            g.FillRectangle(&back, b);
            if (live) {
                double x1 = std::clamp((s.v.n - it.lo) / (double)std::max(1, it.hi - it.lo), 0.0, 1.0);
                bool hot = (it.name == "SWR" && it.scale == "swr" && s.v.n > 80) || (it.name == "ALC" && it.scale == "alc" && s.v.n > 120);
                SolidBrush fill(C(hot ? RGB(0xd0, 0x30, 0x20) : (COLORREF)BLUE));
                g.FillRectangle(&fill, RectF(b.X, b.Y, b.Width * (REAL)x1, b.Height));
            }
            draw_text(g, v, f, C(live ? INK : GREY), RectF(b.GetRight() + S(4), y, (REAL)S(54), (REAL)rh));
        }
    }
    double scope_freq(int x) const {   // the frequency under the mouse, in whole 100 Hz (10 Hz in CW)
        RECT r;
        GetClientRect(scope_.hwnd, &r);
        if (now_.hi <= now_.lo || r.right < 1) return 0;
        double f = now_.lo + (now_.hi - now_.lo) * x / r.right, step = u::starts(cur_mode_, "CW") ? 1e5 : 1e4;
        return std::round(f * step) / step;
    }
    static COLORREF fire(double t) {   // the waterfall: dark blue, through cyan and yellow, to white
        static const COLORREF R[] = {RGB(0, 0, 24), RGB(0, 24, 96), RGB(0, 110, 170), RGB(60, 200, 170), RGB(240, 220, 70), RGB(255, 255, 255)};
        double x = std::clamp(t, 0.0, 1.0) * 5;
        int i = std::min(4, (int)x);
        return mix(R[i], R[i + 1], x - i);
    }
    void draw_scope(Graphics& g, int w, int h) {
        const bool data = !now_.pts.empty() && w > 1 && h > S(16);
        if (!data) g.Clear(Color(255, 8, 12, 20));
        Font f(L"Segoe UI", (REAL)S(11), FontStyleRegular, UnitPixel);
        Color grey(255, 0xa0, 0xb0, 0xc0);
        if (!data) { draw_text(g, connected_ ? "Waiting for the radio's scope..." : "Not connected", f, grey, RectF((REAL)S(8), 0, (REAL)w, (REAL)S(24))); return; }
        const int ax = S(16), sh = waterfall() ? (h - ax) * 45 / 100 : h - ax, fh = h - ax - sh;
        const double amp = now_.pts.size() > 500 ? 200 : 160;
        const int n = (int)now_.pts.size();
        double span = now_.hi - now_.lo;
        // frequency marks
        double step = 1e-6;
        for (int k = 0; span / step > 10; k++) step *= k % 3 == 1 ? 2.5 : 2;
        // The picture is made here, point by point: GDI+ takes ten times as long for it, and a radio sends about 20 sweeps a second.
        const DWORD back = 0x080c14;
        pic_.assign((size_t)w * h, back);
        std::vector<int> marks;
        std::vector<double> at;
        for (double x = std::ceil(now_.lo / step) * step; x < now_.hi; x += step) {
            int px = (int)((x - now_.lo) / span * w);
            if (px >= 0 && px < w) for (int y = 0; y < sh; y++) pic_[(size_t)y * w + px] = 0x283444;
            marks.push_back(px);
            at.push_back(x);
        }
        auto lay = [&](int x, int y, DWORD c, double part) {   // the color over what is there, for this part of the point
            if (part <= 0) return;
            DWORD& d = pic_[(size_t)y * w + x];
            const int p = (int)(std::min(part, 1.0) * 256);
            d = ((((d & 0xff00ff) * (256 - p) + (c & 0xff00ff) * p) >> 8) & 0xff00ff) | ((((d & 0xff00) * (256 - p) + (c & 0xff00) * p) >> 8) & 0xff00);
        };
        auto top = [&](double x) {   // where the line runs, between two points of the sweep
            double i = std::clamp(x * (n - 1) / w, 0.0, (double)(n - 1));
            int k = std::min((int)i, n - 2);
            double v = now_.pts[k] + (now_.pts[k + 1] - now_.pts[k]) * (i - k);
            return sh - std::min(1.0, v / amp) * (sh - 2);
        };
        double y0 = top(0);
        for (int x = 0; x < w; x++) {
            const double y1 = top(x + 1), mid = (y0 + y1) / 2, a = std::min(y0, y1) - 0.5, b = std::max(y0, y1) + 0.5;
            for (int y = std::max(0, (int)mid); y < sh; y++) lay(x, y, 0x1c5a8c, y + 1 - mid);
            for (int y = std::max(0, (int)a); y < sh && y < b; y++) lay(x, y, 0x8cd2ff, std::min(b, y + 1.0) - std::max(a, (double)y));
            y0 = y1;
        }
        // the waterfall, each line at its own frequencies
        static DWORD lut[256];
        static bool made = false;
        if (!made) { for (int i = 0; i < 256; i++) { COLORREF c = fire(i / 160.0); lut[i] = GetBValue(c) | (GetGValue(c) << 8) | (GetRValue(c) << 16); } made = true; }
        const int rows = std::min<int>(fh, (int)fall_.size());
        for (int y = 0; y < rows; y++) {
            const Sweep& s = fall_[y];
            const double a = (now_.lo - s.lo) / (s.hi - s.lo) * s.pts.size(), d = span / (s.hi - s.lo) * s.pts.size() / w;
            DWORD* to = &pic_[(size_t)(sh + ax + y) * w];
            for (int x = 0; x < w; x++) {
                const double k = a + (x + 0.5) * d;
                to[x] = k >= 0 && k < (double)s.pts.size() ? lut[(int)(s.pts[(size_t)k] * 160 / amp)] : lut[0];
            }
        }
        {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            HDC dc = g.GetHDC();
            SetDIBitsToDevice(dc, 0, 0, w, h, 0, 0, 0, h, pic_.data(), &bi, DIB_RGB_COLORS);
            g.ReleaseHDC(dc);
        }
        for (size_t i = 0; i < marks.size(); i++)
            draw_text(g, u::fmt(step < 0.001 ? "%.4f" : "%.3f", at[i]), f, grey, RectF((REAL)(marks[i] - S(40)), (REAL)sh, (REAL)S(80), (REAL)ax), StringAlignmentCenter);
        if (mhz_ > now_.lo && mhz_ < now_.hi) {
            Pen mark(Color(255, 0xff, 0x50, 0x40), (REAL)S(1));
            float x = (float)((mhz_ - now_.lo) / span * w);
            g.DrawLine(&mark, x, 0.0f, x, (REAL)sh);
        }
        if (now_.out) draw_text(g, "OUT OF RANGE", f, Color(255, 0xff, 0x90, 0x60), RectF((REAL)S(8), 0, (REAL)w, (REAL)S(18)));
        if (hover_ >= 0) {
            Pen cross(Color(160, 255, 255, 255));
            g.DrawLine(&cross, (REAL)hover_, 0.0f, (REAL)hover_, (REAL)h);
            bool right = hover_ > w - S(90);
            draw_text(g, u::fmt("%.4f", scope_freq(hover_)), f, Color(255, 255, 255, 255), RectF((REAL)(right ? hover_ - S(84) : hover_ + S(4)), (REAL)S(2), (REAL)S(80), (REAL)S(16)), right ? StringAlignmentFar : StringAlignmentNear);
        }
    }
    void tick() {
        if (link_->sweeps != seen_) {
            {
                std::lock_guard<std::mutex> g(link_->mx);
                seen_ = link_->sweeps;
                for (auto& s : link_->fresh) fall_.push_front(std::move(s));   // every sweep, also when the picture is drawn less often
                link_->fresh.clear();
            }
            while (fall_.size() > 600) fall_.pop_back();
            if (!fall_.empty()) { now_ = fall_.front(); stale_ = true; }
        }
        if (stale_ && u::mono_seconds() - drawn_ >= scope_gap()) { stale_ = false; drawn_ = u::mono_seconds(); scope_.redraw(); }
        if (link_->deadline > 0) freq_.redraw();
        if (scope_on_ && checked(scope_on_) != link_->scope) { set_check(scope_on_, link_->scope); scope_size(link_->scope); }   // the radio would not
    }
};

void RigPanel::heard(const std::shared_ptr<Link>& l, const News& n) {
    if (l != link_ || finished_) return;
    double now = u::mono_seconds();
    bool was = connected_, wair = on_air();
    connected_ = n.connected;
    if (!n.text.empty()) status(n.text, n.connected ? 8 : 1);
    if (n.connected) {
        if (n.tx_known) tx_ = n.tx;
        bool f = false;
        if (now > fhold_ && n.mhz > 0 && n.mhz != mhz_) { mhz_ = n.mhz; f = true; }
        if (n.other > 0 && n.other != other_) { other_ = n.other; f = true; }
        if (!n.mode.empty() && (n.mode != cur_mode_ || (n.filter >= 0 && n.filter != cur_filter_))) {
            cur_mode_ = n.mode;
            if (n.filter >= 0) cur_filter_ = n.filter;
            if (filter_ && n.filter >= 0) for (HWND h : {filter_, filter_lbl_}) ShowWindow(h, n.filter ? SW_SHOWNA : SW_HIDE);   // an older radio names no filter
            for (auto& [k, p] : panel_) { p.set_mode(cur_mode_); p.box.redraw(); }
            f = true;
        }
        if (now > hold_) {
            auto put = [](HWND cb, const Str& v) { if (cb && !v.empty() && !SendMessageW(cb, CB_GETDROPPEDSTATE, 0, 0) && combo_text(cb) != v) set_combo(cb, v); };
            Str b = freq_to_band(mhz_);
            if (SendMessageW(band_, CB_FINDSTRINGEXACT, (WPARAM)-1, (LPARAM)u::W(b).c_str()) != CB_ERR) put(band_, b);
            else if (!SendMessageW(band_, CB_GETDROPPEDSTATE, 0, 0)) SendMessageW(band_, CB_SETCURSEL, (WPARAM)-1, 0);
            put(mode_, cur_mode_);
            if (filter_ && cur_filter_ >= 1 && cur_filter_ <= 3) put(filter_, "FIL" + std::to_string(cur_filter_));
        }
        if (f) { freq_.redraw(); if (IsWindowVisible(scope_.hwnd)) scope_.redraw(); }
        std::set<char> dirty;
        for (auto& [i, v] : n.vals) {
            auto& s = st_[i];
            if (std::find(n.settled.begin(), n.settled.end(), std::make_pair(i, s.change)) != n.settled.end()) s.hold = 0;
            if (now < s.hold) continue;   // still being moved: a newer change is on its way
            if (s.known && s.now == (bool)v && (!v || (v->n == s.v.n && v->text == s.v.text))) continue;
            if (v) { s.known = s.now = true; s.v = *v; } else s.now = false;
            dirty.insert(c_.items[i].tab[0]);
        }
        for (char d : dirty) { if (d == 'M') meters_.redraw(); else if (panel_.count(d)) panel_[d].box.redraw(); }
        if (!n.mems.empty()) { for (auto& m : n.mems) mems_[m.ch] = m; show_memories(); }
        if (n.mem_done) status(std::to_string(mems_.size()) + " memories read.");
        if (auto t = link_->now_doing()) { set_text(status_, t->what + u::fmt(": %d of %d", t->at.load(), t->total.load())); }
        else if (now > say_until_) set_text(status_, n.asked < n.to_ask ? u::fmt("Asking the radio what it knows: %d of %d", n.asked, n.to_ask) : "Connected. Only what this radio answers is shown.");
        if (!was && pages_[std::max(0, TabCtrl_GetCurSel(tabs_))] == 'E' && mems_.empty()) read_memories();
    }
    if (n.connected && n.asked == n.to_ask) for (auto& [k, p] : panel_) if (k != 'U' && u::starts(p.empty, "Asking")) { p.empty = "This radio tells nothing about these."; p.box.redraw(); }
    if (was != connected_) { if (!connected_) tx_ = false; freq_.redraw(); meters_.redraw(); }
    if (wair != on_air() || was != connected_) {
        freq_.redraw();
        meters_.redraw();
        if (ptt_) set_text(ptt_, on_air() ? "Stop transmitting" : "Transmit");
    } else if (ptt_) set_text(ptt_, on_air() ? "Stop transmitting" : "Transmit");
}
void tell(const std::shared_ptr<Link>& l, News n) {
    if (l->stop) return;
    ui::post([l, n]() { if (g_win) g_win->heard(l, n); });
}
bool chosen(App* app, Str& kind, Str& model, int& power) {
    Str t = u::get(app->settings, "rig_type", "none");
    if (t.empty() || t == "none") return false;
    power = (int)u::to_int(u::get(app->settings, "cat_max_power")).value_or(0);
    if (t != "cat") { kind = t; model = t; if (!power) power = 100; return true; }
    model = u::get(app->settings, "cat_model");
    const RadioDef* d = radio_by_name(model);
    if (!d) return false;
    kind = d->protocol;
    if (!power) power = d->max_power;
    return true;
}
}  // namespace

void open_rig_panel(App* app) {
    if (g_win) { ShowWindow(g_win->hwnd, SW_RESTORE); SetForegroundWindow(g_win->hwnd); return; }
    if (app->rig_left_alone()) { info(app, "An external program has the radio. Turn off Tools > External Logging to use Rig Control."); return; }
    Str kind, model;
    int power = 0;
    if (!chosen(app, kind, model, power)) { info(app, "No radio is set up yet. Choose it in Settings, on the Rig tab."); return; }
    new RigPanel(app, kind, model, power);
}
void close_rig_panel() { if (g_win) { g_win->finish(); if (g_win->hwnd) DestroyWindow(g_win->hwnd); } }
bool rig_panel_busy() { return g_win && g_win->working(); }
bool rig_chosen(App* app, Str& kind, Str& model, int& power) { return chosen(app, kind, model, power); }
void rig_panel_receive() { if (g_win) g_win->receive_now(); }
void rig_panel_changed(App* app) {
    if (!g_win) return;
    Str kind, model;
    int power = 0;
    const bool any = chosen(app, kind, model, power);
    if (any && kind == g_win->commands().kind && model == g_win->commands().model) return;
    RECT at;
    const bool placed = !IsIconic(g_win->hwnd) && !IsZoomed(g_win->hwnd) && GetWindowRect(g_win->hwnd, &at);
    close_rig_panel();
    if (any) ui::post([app, placed, at]() {   // again, with what the new radio has
        if (g_win || app->rig_left_alone()) return;
        open_rig_panel(app);
        if (g_win && placed) SetWindowPos(g_win->hwnd, nullptr, at.left, at.top, at.right - at.left, at.bottom - at.top, SWP_NOZORDER | SWP_NOACTIVATE);
    });
}
