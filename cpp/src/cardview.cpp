// eQSL Viewer: the QSL cards in the "My QSL Cards" folder as a scrolling grid of pictures, each opened in its own
// window on a double click, linked to the contact in the log; and the cards in the eQSL.cc inbox downloaded into it.
#include "app.h"
#include "adif.h"
#include "net.h"
#include "paintbox.h"
#include "qsl.h"
#include "undo.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <shlwapi.h>
#include <shellapi.h>
#include <commdlg.h>

using namespace Gdiplus;
using namespace ui;

Str cards_dir(App* app) {
    Str d = u::trim(u::get(app->settings, "qsl_cards_dir"));
    return d.empty() ? u::path_join(u::app_dir(), "My QSL Cards") : d;
}

namespace {
// ------------------------------------------------------------------ one card file
struct Card {
    Str path, file, call, date, time, band, mode;   // date YYYYMMDD, time HHMM, from the file name when it has them
    int64_t mtime = 0;
    Str key() const { return date.empty() ? u::fmt("%lld", (long long)mtime) : date + time; }
};
bool picture_file(const Str& f) {
    size_t d = f.rfind('.');
    Str e = d == Str::npos ? Str() : u::lower(f.substr(d));
    return e == ".jpg" || e == ".jpeg" || e == ".png" || e == ".gif" || e == ".bmp" || e == ".tif" || e == ".tiff";
}
bool all_digits(const Str& s) {
    if (s.empty()) return false;
    for (char c : s) if (!isdigit((unsigned char)c)) return false;
    return true;
}
const StrVec& band_names() {
    static const StrVec v = {"2190m", "630m", "160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "6m",
                             "4m", "2m", "1.25m", "70cm", "33cm", "23cm", "13cm"};
    return v;
}
const StrVec& mode_names() {
    static const StrVec v = {"SSB", "USB", "LSB", "CW", "FM", "AM", "FT8", "FT4", "RTTY", "PSK31", "PSK", "JT65", "JT9", "JS8",
                             "MFSK", "OLIVIA", "SSTV", "DIGITALVOICE", "DSTAR", "C4FM", "DMR", "MSK144", "Q65", "FST4", "HELL", "DATA"};
    return v;
}
bool real_date(const Str& d) {   // YYYYMMDD
    if (d.size() != 8 || !all_digits(d)) return false;
    int y = std::stoi(d.substr(0, 4)), m = std::stoi(d.substr(4, 2)), dd = std::stoi(d.substr(6, 2));
    return y >= 1920 && y <= 2099 && m >= 1 && m <= 12 && dd >= 1 && dd <= 31;
}
// "eQSL_W1AW_20261220_1518_20m_CW.jpg", "W1AW 2026-12-20.png", "W1AW 261220 20m.jpg", "KP4-W1AW.jpg" (a / cannot be in a
// file name), "W1AW AD8MP_20261220_12-37_20MFT8_RecNum_123.jpg": my own callsign and the eQSL record number are passed over.
Card describe(const Str& dir, const Str& file, const Str& mycall) {
    Card c;
    c.file = file;
    c.path = u::path_join(dir, file);
    c.mtime = u::file_mtime(c.path);
    Str s = u::stem(file);
    for (size_t i = 0; i + 10 <= s.size(); i++)   // 2026-12-20 -> 20261220
        if (isdigit((unsigned char)s[i]) && s[i + 4] == '-' && s[i + 7] == '-' && all_digits(s.substr(i, 4)) &&
            all_digits(s.substr(i + 5, 2)) && all_digits(s.substr(i + 8, 2))) {
            s = s.substr(0, i) + s.substr(i, 4) + s.substr(i + 5, 2) + s.substr(i + 8, 2) + s.substr(i + 10);
            break;
        }
    StrVec tok;
    Str cur;
    for (char ch : s) {
        if (ch == '_' || ch == ' ' || ch == ',' || ch == '(' || ch == ')') { if (!cur.empty()) tok.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    if (!cur.empty()) tok.push_back(cur);
    auto is_band = [](const Str& low) { return std::find(band_names().begin(), band_names().end(), low) != band_names().end(); };
    auto is_mode = [](const Str& up) { return std::find(mode_names().begin(), mode_names().end(), up) != mode_names().end(); };
    auto time_tok = [](const Str& t) -> Str {   // 1518 or 15-18
        Str s = t.size() == 5 && t[2] == '-' ? t.substr(0, 2) + t.substr(3) : t;
        if (s.size() != 4 || !all_digits(s) || std::stoi(s.substr(0, 2)) > 23 || std::stoi(s.substr(2)) > 59) return "";
        return s;
    };
    Str mine = u::upper(u::trim(mycall));
    for (size_t i = 0; i < tok.size(); i++) {
        Str t = tok[i], up = u::upper(t), low = u::lower(t);
        if (up == "RECNUM") { i++; continue; }   // eQSL's record number
        Str d = t.size() == 8 ? t : t.size() == 6 && all_digits(t) ? (std::stoi(t.substr(0, 2)) < 70 ? "20" : "19") + t : Str();
        if (c.date.empty() && real_date(d)) {
            c.date = d;
            if (i + 1 < tok.size() && !time_tok(tok[i + 1]).empty()) c.time = time_tok(tok[++i]);
            continue;
        }
        if (c.band.empty() && is_band(low)) { c.band = low; continue; }
        if (c.mode.empty() && is_mode(up)) { c.mode = up; continue; }
        if (c.band.empty() && c.mode.empty()) {   // 20MFT8
            bool done = false;
            for (auto& bn : band_names())
                if (u::starts(low, bn) && is_mode(up.substr(bn.size()))) { c.band = bn; c.mode = up.substr(bn.size()); done = true; break; }
            if (done) continue;
        }
        if (c.call.empty()) {
            Str call = u::replace_all(up, "-", "/");
            if (call.size() >= 3 && call.size() <= 14 && call != mine && call_valid(call)) c.call = call;
        }
    }
    return c;
}
std::vector<Card> scan(const Str& dir, const Str& mycall) {
    std::vector<Card> v;
    for (auto& f : u::list_dir(dir)) if (picture_file(f)) v.push_back(describe(dir, f, mycall));
    return v;
}
Str nice_date(const Str& d) { return fmt_date(d); }
Str nice_time(const Str& t) { return t.size() == 4 ? t.substr(0, 2) + ":" + t.substr(2, 2) : t; }

// A picture file read whole (nothing stays open), at most max_w wide, or null.
Bitmap* load_picture(const Str& path, int max_w = 0) {
    Str bytes;
    if (!u::read_file(path, bytes) || bytes.empty()) return nullptr;
    IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!st) return nullptr;
    std::unique_ptr<Bitmap> src(Bitmap::FromStream(st));
    st->Release();
    if (!src || src->GetLastStatus() != Ok || !src->GetWidth() || !src->GetHeight()) return nullptr;
    double k = max_w > 0 ? std::min(1.0, (double)max_w / src->GetWidth()) : 1.0;
    int w = std::max(1, (int)(src->GetWidth() * k)), h = std::max(1, (int)(src->GetHeight() * k));
    auto* out = new Bitmap(w, h, PixelFormat24bppRGB);
    Graphics g(out);
    g.Clear(Color(255, 255, 255));
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.DrawImage(src.get(), 0, 0, w, h);
    out->SetResolution(src->GetHorizontalResolution(), src->GetVerticalResolution());
    return out;
}

// The contact a card confirms: same callsign, and the same day (closest time) when the file name has a date.
std::optional<Row> logged(App* app, const Card& c) {
    if (c.call.empty()) return std::nullopt;
    auto rows = app->log->previous_qsos(c.call);
    if (rows.empty()) return std::nullopt;
    if (c.date.empty()) return rows.front();
    std::optional<Row> best;
    int best_d = 1 << 30;
    for (auto& r : rows) {
        if (u::get(r, "qso_date") != c.date) continue;
        if (!c.band.empty() && u::lower(u::get(r, "band")) != c.band) continue;
        int d = 0;
        if (c.time.size() == 4) {
            Str t = u::get(r, "time_on");
            if (t.size() >= 4) d = std::abs((std::stoi(t.substr(0, 2)) * 60 + std::stoi(t.substr(2, 2))) -
                                            (std::stoi(c.time.substr(0, 2)) * 60 + std::stoi(c.time.substr(2, 2))));
        }
        if (d < best_d) { best_d = d; best = r; }
    }
    return best;
}
Str logged_text(const std::optional<Row>& q) {
    if (!q) return "Not found in the log";
    Str t = "Logged " + nice_date(u::get(*q, "qso_date")) + " " + nice_time(u::get(*q, "time_on").substr(0, 4)) + "  " +
            u::get(*q, "band") + " " + adif_to_display_mode(u::get(*q, "mode"), u::get(*q, "submode"));
    StrVec got;
    if (u::get(*q, "qsl_rcvd") == "Y") got.push_back("QSL");
    if (u::get(*q, "eqsl_qsl_rcvd") == "Y") got.push_back("eQSL");
    if (!got.empty()) t += "  -  " + u::join(got, " and ") + " received";
    return t;
}
// Marks the contact's card received: paper QSL or eQSL, with today's date, as one undo step.
bool mark_received(App* app, const Row& q, bool eqsl) {
    long long id = u::to_int(u::get(q, "id")).value_or(0);
    if (!id) return false;
    StrVec cols = eqsl ? StrVec{"eqsl_qsl_rcvd"} : StrVec{"qsl_rcvd", "qslrdate"};   // the log keeps no eQSL received date
    Row set = eqsl ? Row{{"eqsl_qsl_rcvd", "Y"}} : Row{{"qsl_rcvd", "Y"}, {"qslrdate", u::utc_str("%Y%m%d")}};
    undo::save(app->log->cfg->conn(), *app->log, "log", eqsl ? "mark eQSL received" : "mark QSL received", {id}, false, cols);
    app->undo_changed();
    app->log->update_qso(id, set);
    app->refresh_log();
    return true;
}
bool print_picture(ui::Window* owner, Bitmap* pic) {
    PRINTDLGW pd{};
    pd.lStructSize = sizeof pd;
    pd.hwndOwner = owner->hwnd;
    pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS;
    BOOL ok = PrintDlgW(&pd);
    if (pd.hDevMode) GlobalFree(pd.hDevMode);
    if (pd.hDevNames) GlobalFree(pd.hDevNames);
    if (!ok || !pd.hDC) return false;
    HDC dc = pd.hDC;
    DOCINFOW di{sizeof di};
    di.lpszDocName = L"OpenLogBook QSL card";
    bool done = false;
    if (StartDocW(dc, &di) > 0 && StartPage(dc) > 0) {
        const int dx = GetDeviceCaps(dc, LOGPIXELSX), pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
        double iw = pic->GetWidth(), ih = pic->GetHeight();
        // the card's own size when it says so (or 5.5 in wide), never bigger than the page
        double res = pic->GetHorizontalResolution();
        double w_in = res > 100 ? iw / res : 5.5;
        double w = std::min({w_in * dx, (double)pw, ph * iw / ih}), h = w * ih / iw;
        Graphics g(dc);
        g.SetPageUnit(UnitPixel);
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.DrawImage(pic, RectF((REAL)((pw - w) / 2), (REAL)((ph - h) / 4), (REAL)w, (REAL)h));
        done = EndPage(dc) > 0 && EndDoc(dc) > 0;
    }
    DeleteDC(dc);
    return done;
}

// ------------------------------------------------------------------ one card in its own window
class CardWin : public ui::Window {
public:
    using Nav = std::function<std::optional<Card>(const Str& path, int step)>;   // the card before / after in the grid
    CardWin(App* app, const Card& c, Nav nav) : app_(app), nav_(nav) {
        create("QSL card", 1000, 720, app, true, false, 480, 360);
        root.margin = S(6);
        root.col_weight(0, 1);
        root.row_weight(0, 1);
        box_.create(this);
        box_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        box_.click = [this](int, int) { fit_ = !fit_; box_.redraw(); };
        box_.wheel = [this](int d, bool) { go(d > 0 ? -1 : 1); };
        root.add(box_.hwnd, 0, 0, S(600), S(400), ui::NSEW);
        info_ = label("", f_normal, SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        root.add(info_, 1, 0, S(400), S(24), ui::EW);
        HMENU bar = CreateMenu(), fm = CreatePopupMenu(), vm = CreatePopupMenu(), lm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 1, L"Copy\tCtrl+C");
        AppendMenuW(fm, MF_STRING, 2, L"Print...\tCtrl+P");
        AppendMenuW(fm, MF_STRING, 3, L"Open in the picture program");
        AppendMenuW(fm, MF_STRING, 4, L"Show in its folder");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 5, L"Close\tEsc");
        AppendMenuW(vm, MF_STRING, 11, L"Fit in the window");
        AppendMenuW(vm, MF_STRING, 12, L"Actual size");
        AppendMenuW(vm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(vm, MF_STRING, 13, L"Previous card\tLeft");
        AppendMenuW(vm, MF_STRING, 14, L"Next card\tRight");
        AppendMenuW(lm, MF_STRING, 21, L"Mark QSL card received");
        AppendMenuW(lm, MF_STRING, 22, L"Mark eQSL received");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"View");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)lm, L"Log");
        SetMenu(hwnd, bar);
        on_menu(1, [this]() { copy(); });
        on_menu(2, [this]() { if (pic_ && print_picture(this, pic_.get())) set_text(info_, "Sent to the printer"); });
        on_menu(3, [this]() { ShellExecuteW(hwnd, L"open", u::W(card_.path).c_str(), nullptr, nullptr, SW_SHOWNORMAL); });
        on_menu(4, [this]() { ShellExecuteW(nullptr, L"open", L"explorer.exe", u::W("/select,\"" + card_.path + "\"").c_str(), nullptr, SW_SHOWNORMAL); });
        on_menu(5, [this]() { close(); });
        on_menu(11, [this]() { fit_ = true; box_.redraw(); });
        on_menu(12, [this]() { fit_ = false; box_.redraw(); });
        on_menu(13, [this]() { go(-1); });
        on_menu(14, [this]() { go(1); });
        on_menu(21, [this]() { mark(false); });
        on_menu(22, [this]() { mark(true); });
        destroy_later();
        load(c);
        show();
    }
    bool pre_translate(MSG& m) override {
        if (m.message != WM_KEYDOWN || GetAncestor(m.hwnd, GA_ROOT) != hwnd) return false;
        bool ctrl = GetKeyState(VK_CONTROL) < 0;
        if (ctrl && m.wParam == 'C') { copy(); return true; }
        if (ctrl && m.wParam == 'P') { if (pic_) print_picture(this, pic_.get()); return true; }
        if (m.wParam == VK_LEFT || m.wParam == VK_PRIOR) { go(-1); return true; }
        if (m.wParam == VK_RIGHT || m.wParam == VK_NEXT) { go(1); return true; }
        if (m.wParam == VK_ESCAPE) { close(); return true; }
        return false;
    }
private:
    App* app_;
    Nav nav_;
    Card card_;
    std::unique_ptr<Bitmap> pic_;
    std::optional<Row> q_;
    PaintBox box_;
    HWND info_ = nullptr;
    bool fit_ = true;
    void load(const Card& c) {
        card_ = c;
        pic_.reset(load_picture(c.path));
        q_ = logged(app_, c);
        Str t = c.call.empty() ? c.file : c.call;
        if (!c.date.empty()) t += "  " + nice_date(c.date);
        set_title("QSL card - " + t);
        show_info();
        box_.redraw();
    }
    void show_info() {
        Str s = card_.call.empty() ? card_.file + "  -  no callsign in the file name" : logged_text(q_);
        if (!pic_) s = "This file could not be read as a picture: " + card_.file;
        set_text(info_, s);
    }
    void go(int step) {
        if (auto c = nav_(card_.path, step)) load(*c);
    }
    void copy() {
        if (pic_) set_text(info_, copy_bitmap(hwnd, pic_.get()) ? "The card is on the clipboard" : "The clipboard could not be opened");
    }
    void mark(bool eqsl) {
        if (!q_) { ui::warn(this, card_.call.empty() ? "The file name has no callsign, so the contact is not known."
                                                     : "No contact with " + card_.call + " was found in the log" +
                                                           (card_.date.empty() ? Str(".") : " on " + nice_date(card_.date) + ".")); return; }
        if (mark_received(app_, *q_, eqsl)) { q_ = logged(app_, card_); show_info(); }
    }
    void draw(Graphics& g, int w, int h) {
        SolidBrush back(Color(255, 0x30, 0x33, 0x38));
        g.FillRectangle(&back, 0, 0, w, h);
        if (!pic_) return;
        double iw = pic_->GetWidth(), ih = pic_->GetHeight();
        double k = fit_ ? std::min((double)(w - 16) / iw, (double)(h - 16) / ih) : 1.0;
        if (fit_ && k > 2) k = 2;
        double dw = iw * k, dh = ih * k;
        g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
        g.DrawImage(pic_.get(), RectF((REAL)((w - dw) / 2), (REAL)((h - dh) / 2), (REAL)dw, (REAL)dh));
    }
};

// ------------------------------------------------------------------ the grid
class Viewer : public ui::Window {
public:
    static Viewer* g_win;
    explicit Viewer(App* app) : app_(app) {
        size_ = (int)std::clamp<long long>(u::to_int(u::get(app->settings, "cards_size", "1")).value_or(1), 0, 3);
        sort_ = (int)std::clamp<long long>(u::to_int(u::get(app->settings, "cards_sort", "0")).value_or(0), 0, 2);
        create("eQSL Viewer - My QSL Cards", 1100, 760, app, true, false, 560, 420);
        root.margin = S(8);
        root.vgap = S(6);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        ui::Grid* top = root.add_grid(0, 0, ui::EW);
        top->hgap = S(8);
        top->col_weight(2, 1);
        HWND fl = label("Find", nullptr, SS_CENTERIMAGE);
        top->add(fl, 0, 0, text_w("Find") + S(4), edit_h(), ui::W_);
        find_ = edit();
        top->add(find_, 0, 1, edit_w(18), edit_h(), ui::W_);
        on_command(find_, [this](int code) { if (code == EN_CHANGE) { filter(); } });
        count_ = label("", nullptr, SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS);
        top->add(count_, 0, 2, S(200), edit_h(), ui::EW);
        grid_.create(this, WS_VSCROLL);
        grid_.paint = [this](Graphics& g, int w, int h) { draw(g, w, h); };
        grid_.click = [this](int x, int y) { sel_ = hit(x, y); SetFocus(grid_.hwnd); grid_.redraw(); };
        grid_.dblclick = [this](int x, int y) { int i = hit(x, y); if (i >= 0) open(i); };
        grid_.wheel = [this](int d, bool ctrl) {
            if (ctrl) set_size(size_ + (d > 0 ? 1 : -1));
            else scroll_to(top_ - d * cell_h() / 120 / 2);
        };
        grid_.vscroll = [this](int code) { on_vscroll(code); };
        root.add(grid_.hwnd, 1, 0, S(500), S(300), ui::NSEW);

        HMENU bar = CreateMenu(), fm = CreatePopupMenu(), vm = CreatePopupMenu(), sm = CreatePopupMenu(), om = CreatePopupMenu(),
              hm = CreatePopupMenu();
        AppendMenuW(fm, MF_STRING, 1, L"Open the card\tEnter");
        AppendMenuW(fm, MF_STRING, 2, L"Download new cards from eQSL.cc...");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 3, L"Open the My QSL Cards folder");
        AppendMenuW(fm, MF_STRING, 4, L"Change folder...");
        AppendMenuW(fm, MF_STRING, 5, L"Refresh\tF5");
        AppendMenuW(fm, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(fm, MF_STRING, 6, L"Close");
        static const wchar_t* sizes[] = {L"Small", L"Medium", L"Large", L"Extra large"};
        for (int i = 0; i < 4; i++) AppendMenuW(sm, MF_STRING, 10 + i, sizes[i]);
        static const wchar_t* sorts[] = {L"Newest first", L"Oldest first", L"By callsign"};
        for (int i = 0; i < 3; i++) AppendMenuW(om, MF_STRING, 20 + i, sorts[i]);
        AppendMenuW(vm, MF_POPUP, (UINT_PTR)sm, L"Card size (Ctrl+wheel)");
        AppendMenuW(vm, MF_POPUP, (UINT_PTR)om, L"Order");
        AppendMenuW(hm, MF_STRING, 30, L"eQSL Viewer in the guide");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)fm, L"File");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)vm, L"View");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)hm, L"Help");
        SetMenu(hwnd, bar);
        size_menu_ = sm;
        sort_menu_ = om;
        CheckMenuRadioItem(sm, 10, 13, 10 + size_, MF_BYCOMMAND);
        CheckMenuRadioItem(om, 20, 22, 20 + sort_, MF_BYCOMMAND);
        on_menu(1, [this]() { if (sel_ >= 0) open(sel_); });
        on_menu(2, [this]() { download_eqsl(app_, this); });
        on_menu(3, [this]() { open_cards_folder(app_); });
        on_menu(4, [this]() {
            Str d = ui::pick_folder(this, "Choose the folder with your QSL cards", cards_dir(app_));
            if (d.empty()) return;
            Str def = u::path_join(u::app_dir(), "My QSL Cards");
            Str v = u::lower(d) == u::lower(def) ? Str() : d;
            app_->settings["qsl_cards_dir"] = v;
            app_->log->set_settings({{"qsl_cards_dir", v}});
            reload();
        });
        on_menu(5, [this]() { reload(); });
        on_menu(6, [this]() { close(); });
        for (int i = 0; i < 4; i++) on_menu(10 + i, [this, i]() { set_size(i); });
        for (int i = 0; i < 3; i++) on_menu(20 + i, [this, i]() {
            sort_ = i;
            CheckMenuRadioItem(sort_menu_, 20, 22, 20 + i, MF_BYCOMMAND);
            app_->settings["cards_sort"] = std::to_string(i);
            app_->log->set_settings({{"cards_sort", std::to_string(i)}});
            filter();
        });
        on_menu(30, []() { open_guide(); });
        on_destroy = [this]() {
            *alive_ = false;
            g_win = nullptr;
        };
        destroy_later();
        show();
        reload();
    }
    ~Viewer() override { for (auto& [k, v] : thumbs_) delete v.second; }
    bool pre_translate(MSG& m) override {
        if (m.message != WM_KEYDOWN || GetAncestor(m.hwnd, GA_ROOT) != hwnd) return false;
        if (m.wParam == VK_F5) { reload(); return true; }
        if (m.hwnd == find_) {
            if (m.wParam == VK_DOWN) { SetFocus(grid_.hwnd); if (sel_ < 0 && !shown_.empty()) select(0); return true; }
            return false;
        }
        int cols = columns();
        switch (m.wParam) {
            case VK_RETURN: if (sel_ >= 0) open(sel_); return true;
            case VK_LEFT: select(sel_ - 1); return true;
            case VK_RIGHT: select(sel_ + 1); return true;
            case VK_UP: select(sel_ - cols); return true;
            case VK_DOWN: select(sel_ < 0 ? 0 : sel_ + cols); return true;
            case VK_PRIOR: scroll_to(top_ - page()); return true;
            case VK_NEXT: scroll_to(top_ + page()); return true;
            case VK_HOME: select(0); return true;
            case VK_END: select((int)shown_.size() - 1); return true;
        }
        return false;
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_MOUSEWHEEL) { SendMessageW(grid_.hwnd, msg, wp, lp); return 0; }
        if (msg == WM_SIZE) { LRESULT r = Window::handle(msg, wp, lp); scroll_to(top_); return r; }
        if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE && !cards_.empty()) { logged_.clear(); grid_.redraw(); }   // marks may have changed
        return Window::handle(msg, wp, lp);
    }
    void reload() {
        Str dir = cards_dir(app_);
        cards_ = scan(dir, u::get(app_->settings, "station_callsign"));
        logged_.clear();
        filter();
        if (cards_.empty())
            set_text(count_, u::dir_exists(dir) ? "No pictures in " + dir + " yet." : "Put your QSL card pictures in " + dir + " (File > Open the My QSL Cards folder).");
    }
private:
    App* app_;
    PaintBox grid_;
    HWND find_ = nullptr, count_ = nullptr;
    HMENU size_menu_ = nullptr, sort_menu_ = nullptr;
    std::vector<Card> cards_, shown_;
    std::map<Str, std::pair<int, Bitmap*>> thumbs_;   // path -> width it was made for, picture
    std::set<Str> asked_;                             // being made now
    std::map<Str, Str> logged_;                       // path -> text under the card
    int size_ = 1, sort_ = 0, sel_ = -1, top_ = 0;
    bool loading_ = false;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

    int cell_w() { static const int W[] = {170, 250, 360, 520}; return S(W[size_]); }
    int pic_h() { return cell_w() * 2 / 3; }
    int cell_h() { return pic_h() + S(44); }
    int gap() { return S(12); }
    int columns() {
        RECT r;
        GetClientRect(grid_.hwnd, &r);
        return std::max(1, (int)(r.right - gap()) / (cell_w() + gap()));
    }
    int page() { RECT r; GetClientRect(grid_.hwnd, &r); return std::max(1, (int)r.bottom - cell_h() / 2); }
    int total_h() {
        int rows = ((int)shown_.size() + columns() - 1) / columns();
        return gap() + rows * (cell_h() + gap());
    }
    void set_size(int s) {
        s = std::clamp(s, 0, 3);
        if (s == size_) return;
        int first = first_visible();
        size_ = s;
        CheckMenuRadioItem(size_menu_, 10, 13, 10 + s, MF_BYCOMMAND);
        app_->settings["cards_size"] = std::to_string(s);
        app_->log->set_settings({{"cards_size", std::to_string(s)}});
        scroll_to(first / columns() * (cell_h() + gap()));   // the same cards stay in view
    }
    int first_visible() { return std::min((int)shown_.size(), top_ / (cell_h() + gap()) * columns()); }
    void filter() {
        Str f = u::upper(u::trim(text(find_)));
        shown_.clear();
        for (auto& c : cards_)
            if (f.empty() || u::contains(c.call, f) || u::contains(u::upper(c.file), f)) shown_.push_back(c);
        std::stable_sort(shown_.begin(), shown_.end(), [this](const Card& a, const Card& b) {
            if (sort_ == 2) return a.call != b.call ? (a.call.empty() ? false : b.call.empty() ? true : a.call < b.call) : a.key() > b.key();
            return sort_ == 0 ? a.key() > b.key() : a.key() < b.key();
        });
        sel_ = shown_.empty() ? -1 : std::min(sel_, (int)shown_.size() - 1);
        Str n = u::commas((long long)shown_.size()) + (shown_.size() == 1 ? " card" : " cards");
        if (shown_.size() != cards_.size()) n += " of " + u::commas((long long)cards_.size());
        set_text(count_, n + " in " + cards_dir(app_) + ".   Double-click a card to open it.");
        scroll_to(0);
    }
    void scroll_to(int y) {
        RECT r;
        GetClientRect(grid_.hwnd, &r);
        int maxy = std::max(0, total_h() - (int)r.bottom);
        top_ = std::clamp(y, 0, maxy);
        SCROLLINFO si{sizeof si, SIF_ALL, 0, std::max(0, total_h() - 1), (UINT)std::max(1L, r.bottom), top_, 0};
        SetScrollInfo(grid_.hwnd, SB_VERT, &si, TRUE);
        grid_.redraw();
    }
    void on_vscroll(int code) {
        SCROLLINFO si{sizeof si, SIF_ALL};
        GetScrollInfo(grid_.hwnd, SB_VERT, &si);
        int y = top_, line = cell_h() / 4;
        switch (code) {
            case SB_LINEUP: y -= line; break;
            case SB_LINEDOWN: y += line; break;
            case SB_PAGEUP: y -= page(); break;
            case SB_PAGEDOWN: y += page(); break;
            case SB_THUMBTRACK: case SB_THUMBPOSITION: y = si.nTrackPos; break;
            case SB_TOP: y = 0; break;
            case SB_BOTTOM: y = total_h(); break;
            default: return;
        }
        scroll_to(y);
    }
    RECT cell(int i) {
        int cols = columns(), x0 = 0;
        RECT r;
        GetClientRect(grid_.hwnd, &r);
        x0 = std::max(0, ((int)r.right - cols * (cell_w() + gap()) + gap()) / 2);   // centred
        int c = i % cols, row = i / cols;
        int x = x0 + c * (cell_w() + gap()), y = gap() + row * (cell_h() + gap()) - top_;
        return RECT{x, y, x + cell_w(), y + cell_h()};
    }
    int hit(int x, int y) {
        for (size_t i = 0; i < shown_.size(); i++) {
            RECT r = cell((int)i);
            if (r.top > y) break;
            if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return (int)i;
        }
        return -1;
    }
    void select(int i) {
        if (shown_.empty()) return;
        sel_ = std::clamp(i, 0, (int)shown_.size() - 1);
        RECT c = cell(sel_), r;
        GetClientRect(grid_.hwnd, &r);
        if (c.top < 0) scroll_to(top_ + c.top - gap());
        else if (c.bottom > r.bottom) scroll_to(top_ + c.bottom - r.bottom + gap());
        else grid_.redraw();
    }
    void open(int i) {
        if (i < 0 || i >= (int)shown_.size()) return;
        sel_ = i;
        grid_.redraw();
        new CardWin(app_, shown_[(size_t)i], [this, alive = alive_](const Str& path, int step) -> std::optional<Card> {
            if (!*alive) return std::nullopt;
            for (size_t k = 0; k < shown_.size(); k++)
                if (shown_[k].path == path) {
                    long n = (long)k + step;
                    if (n < 0 || n >= (long)shown_.size()) return std::nullopt;
                    select((int)n);
                    return shown_[(size_t)n];
                }
            return std::nullopt;
        });
    }
    Str under(const Card& c) {
        auto it = logged_.find(c.path);
        if (it != logged_.end()) return it->second;
        Str t = c.call.empty() ? Str() : logged_text(logged(app_, c));
        logged_[c.path] = t;
        return t;
    }
    static Color tint(COLORREF c) { return Color(255, GetRValue(c), GetGValue(c), GetBValue(c)); }
    void draw(Graphics& g, int w, int h) {
        SolidBrush back(tint(ui::paper(RGB(0xee, 0xf0, 0xf3)))), white(tint(theme.box)), ink(tint(ui::ink(RGB(0x20, 0x24, 0x2a)))),
            grey(tint(ui::ink(RGB(0x60, 0x66, 0x70)))), sel(tint(ui::paper(RGB(0xcf, 0xe1, 0xff))));
        g.FillRectangle(&back, 0, 0, w, h);
        FontFamily ff(L"Segoe UI");
        Font big(&ff, (REAL)S(size_ ? 13 : 12), FontStyleBold, UnitPixel), small(&ff, (REAL)S(size_ ? 11 : 10), FontStyleRegular, UnitPixel);
        StringFormat sf;
        sf.SetTrimming(StringTrimmingEllipsisCharacter);
        sf.SetFormatFlags(StringFormatFlagsNoWrap);
        std::vector<Str> want;
        const int need_w = cell_w();
        for (size_t i = 0; i < shown_.size(); i++) {
            RECT r = cell((int)i);
            if (r.bottom < 0) continue;
            if (r.top > h) break;
            const Card& c = shown_[i];
            if ((int)i == sel_) g.FillRectangle(&sel, (REAL)r.left - S(5), (REAL)r.top - S(5), (REAL)cell_w() + S(10), (REAL)cell_h() + S(6));
            RectF pr((REAL)r.left, (REAL)r.top, (REAL)cell_w(), (REAL)pic_h());
            auto t = thumbs_.find(c.path);
            if (t != thumbs_.end() && t->second.second) {
                Bitmap* b = t->second.second;
                double k = std::min(pr.Width / b->GetWidth(), pr.Height / b->GetHeight());
                REAL dw = (REAL)(b->GetWidth() * k), dh = (REAL)(b->GetHeight() * k);
                Pen edge(Color(255, 0xc8, 0xcc, 0xd2), 1);
                RectF d(pr.X + (pr.Width - dw) / 2, pr.Y + (pr.Height - dh) / 2, dw, dh);
                g.DrawImage(b, d);
                g.DrawRectangle(&edge, d);
            } else {
                g.FillRectangle(&white, pr);
                g.DrawString(t != thumbs_.end() ? L"Cannot be read" : L"Loading...", -1, &small, PointF(pr.X + S(8), pr.Y + S(8)), &grey);
            }
            if ((t == thumbs_.end() || t->second.first < need_w * 4 / 5) && !asked_.count(c.path)) want.push_back(c.path);
            Str l1 = c.call.empty() ? c.file : c.call + (c.date.empty() ? Str() : "  " + nice_date(c.date)) +
                                                   (c.band.empty() ? Str() : "  " + c.band) + (c.mode.empty() ? Str() : " " + c.mode);
            Str l2 = c.call.empty() ? Str() : under(c);
            g.DrawString(u::W(l1).c_str(), -1, &big, RectF((REAL)r.left, (REAL)(r.top + pic_h() + S(3)), (REAL)cell_w(), (REAL)S(19)), &sf, &ink);
            g.DrawString(u::W(l2).c_str(), -1, &small, RectF((REAL)r.left, (REAL)(r.top + pic_h() + S(22)), (REAL)cell_w(), (REAL)S(17)), &sf, &grey);
        }
        if (!want.empty() && !loading_) make_thumbs(want);
    }
    // Small copies of the cards in view, made in the background a few at a time.
    void make_thumbs(std::vector<Str> paths) {
        if (paths.size() > 12) paths.resize(12);
        loading_ = true;
        for (auto& p : paths) asked_.insert(p);
        int w = cell_w() * 3 / 2;   // a little sharper than the cell
        using R = std::vector<std::pair<Str, Bitmap*>>;
        auto alive = alive_;
        ui::run_bg<R>(
            [paths, w]() {
                R r;
                for (auto& p : paths) r.push_back({p, load_picture(p, w)});
                return r;
            },
            [this, alive, w](R r) {
                if (!*alive) { for (auto& x : r) delete x.second; return; }
                loading_ = false;
                for (auto& [p, b] : r) {
                    asked_.erase(p);
                    auto it = thumbs_.find(p);
                    if (it != thumbs_.end()) delete it->second.second;
                    thumbs_[p] = {b ? w : 1 << 30, b};   // one that cannot be read is not tried again
                }
                trim_thumbs();
                grid_.redraw();
            },
            [this, alive](const Str&) { if (*alive) loading_ = false; });
    }
    void trim_thumbs() {   // keep memory in check with thousands of cards: drop the ones far out of view
        if (thumbs_.size() < 400) return;
        std::set<Str> keep;
        int first = first_visible(), n = columns() * 12;
        for (int i = std::max(0, first - n); i < std::min((int)shown_.size(), first + 2 * n); i++) keep.insert(shown_[(size_t)i].path);
        for (auto it = thumbs_.begin(); it != thumbs_.end();)
            if (!keep.count(it->first)) { delete it->second.second; it = thumbs_.erase(it); }
            else ++it;
    }
};
Viewer* Viewer::g_win = nullptr;

// ------------------------------------------------------------------ eQSL.cc inbox
Str eqsl_base() { Str b = u::env("HAMLOG_EQSL_URL"); return b.empty() ? Str("https://www.eqsl.cc") : b; }   // a local server in tests
Str strip_tags(const Str& html) {
    Str o;
    bool tag = false;
    for (char c : html) {
        if (c == '<') tag = true;
        else if (c == '>') { tag = false; o += ' '; }
        else if (!tag) o += c;
    }
    Str s;
    for (char c : o) { if (isspace((unsigned char)c)) { if (!s.empty() && s.back() != ' ') s += ' '; } else s += c; }
    return u::trim(s);
}
Str abs_url(const Str& href) {
    if (u::starts(u::lower(href), "http")) return href;
    if (u::starts(href, "../")) return eqsl_base() + "/" + href.substr(3);
    if (u::starts(href, "/")) return eqsl_base() + href;
    return eqsl_base() + "/qslcard/" + href;
}
Str eqsl_file_name(const AdifRecord& r) {
    auto g = [&](const char* k) { auto it = r.find(k); return it == r.end() ? Str() : u::trim(it->second); };
    Str call = u::replace_all(u::upper(g("CALL")), "/", "-"), mode = u::upper(g("MODE")), sub = u::upper(g("SUBMODE"));
    if (!sub.empty() && mode != "SSB") mode = sub;
    return "eQSL_" + call + "_" + g("QSO_DATE") + "_" + g("TIME_ON").substr(0, 4) + "_" + u::lower(g("BAND")) + "_" + mode + ".jpg";
}
struct Inbox { std::vector<AdifRecord> all, todo; Str error; };
Inbox read_inbox(const Str& user, const Str& pass, const Str& since, const Str& dir) {
    Inbox in;
    Str url = eqsl_base() + "/qslcard/DownloadInBox.cfm?username=" + u::url_encode(user) + "&password=" + u::url_encode(pass);
    if (!since.empty()) url += "&RcvdSince=" + since;
    auto r = http_get(url, 60000);
    if (!r.ok()) { in.error = r.error.empty() ? "eQSL.cc answered " + std::to_string(r.status) : r.error; return in; }
    if (!u::contains(r.body, "Your ADIF log file has been built")) {
        Str t = strip_tags(r.body);
        in.error = t.empty() ? Str("eQSL.cc sent no list") : t.substr(0, 300);
        return in;
    }
    Str low = u::lower(r.body);
    size_t e = low.find(".adi file</a>");
    size_t h = e == Str::npos ? Str::npos : low.rfind("href=\"", e);
    if (h == Str::npos) { in.error = "the link to the list was not found in eQSL.cc's answer"; return in; }
    Str href = r.body.substr(h + 6, r.body.find('"', h + 6) - (h + 6));
    auto a = http_get(abs_url(href), 120000);
    if (!a.ok()) { in.error = a.error.empty() ? "eQSL.cc answered " + std::to_string(a.status) : a.error; return in; }
    in.all = parse_adif(a.body);
    for (auto& rec : in.all)
        if (!rec.count("CALL") || !rec.count("QSO_DATE")) continue;
        else if (!u::file_exists(u::path_join(dir, eqsl_file_name(rec)))) in.todo.push_back(rec);
    return in;
}
// One card picture; "" on success, else why not.
Str fetch_card(const Str& user, const Str& pass, const AdifRecord& rec, const Str& path) {
    auto g = [&](const char* k) { auto it = rec.find(k); return it == rec.end() ? Str() : u::trim(it->second); };
    Str d = g("QSO_DATE"), t = g("TIME_ON") + "0000";
    Str url = eqsl_base() + "/qslcard/GeteQSL.cfm?username=" + u::url_encode(user) + "&password=" + u::url_encode(pass) +
              "&CallsignFrom=" + u::url_encode(g("CALL")) + "&QSOYear=" + d.substr(0, 4) + "&QSOMonth=" + d.substr(4, 2) +
              "&QSODay=" + d.substr(6, 2) + "&QSOHour=" + t.substr(0, 2) + "&QSOMinute=" + t.substr(2, 2) +
              "&QSOBand=" + u::url_encode(g("BAND")) + "&QSOMode=" + u::url_encode(g("MODE"));
    auto r = http_get(url, 60000);
    if (!r.ok()) return r.error.empty() ? "eQSL.cc answered " + std::to_string(r.status) : r.error;
    Str low = u::lower(r.body);
    size_t i = low.find("<img src=\"");
    if (i == Str::npos) { Str s = strip_tags(r.body); return s.empty() ? Str("no picture") : s.substr(0, 200); }
    Str src = r.body.substr(i + 10, r.body.find('"', i + 10) - (i + 10));
    auto img = http_get(abs_url(src), 60000);
    if (!img.ok() || img.body.size() < 500) return "the picture could not be fetched";
    if (!u::write_file(path, img.body)) return "could not write " + path;
    return "";
}
}  // namespace

void open_cards_folder(App* app) {
    Str d = cards_dir(app);
    u::make_dirs(d);
    ShellExecuteW(nullptr, L"open", u::W(d).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
void open_card_viewer(App* app) {
    if (auto* w = Viewer::g_win) {
        if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
        SetForegroundWindow(w->hwnd);
        w->reload();
        return;
    }
    Viewer::g_win = new Viewer(app);
}
// The cards in the eQSL.cc inbox that are not in the folder yet: the list first, then the pictures at 4 a minute,
// as eQSL.cc asks. Afterwards, the matching contacts can be marked eQSL received.
void download_eqsl(App* app, ui::Window* parent) {
    Str user = u::trim(u::get(app->settings, "eqsl_user")), pass = u::get(app->settings, "eqsl_password");
    if (user.empty() || pass.empty()) {
        if (ui::ask(parent, "Enter your eQSL.cc username and password in Settings > Online Data (eQSL.cc section) first.\n\nOpen Settings now?"))
            app->open_settings(1);
        return;
    }
    Str dir = cards_dir(app);
    u::make_dirs(dir);
    auto* dlg = new ui::ProgressDialog(parent, "eQSL.cc");
    dlg->set_status("Getting the list of cards in your eQSL.cc inbox...");
    Str since = u::get(app->settings, "eqsl_rcvd_since"), started = u::utc_str("%Y%m%d%H%M");
    ui::run_bg<Inbox>([user, pass, since, dir]() { return read_inbox(user, pass, since, dir); },
        [app, parent, dlg, user, pass, dir, started](Inbox in) {
            dlg->finish();
            if (!in.error.empty()) { ui::error(parent, "eQSL.cc: " + in.error); return; }
            auto save_since = [app, started]() {
                app->settings["eqsl_rcvd_since"] = started;
                app->log->set_settings({{"eqsl_rcvd_since", started}});
            };
            if (in.todo.empty()) {
                save_since();
                ui::info(parent, in.all.empty() ? "No new cards in your eQSL.cc inbox." : "All " + u::commas((long long)in.all.size()) + " cards are already in " + dir + ".");
                return;
            }
            Str gap_env = u::env("HAMLOG_EQSL_GAP_MS");
            int gap = gap_env.empty() ? 15000 : (int)u::to_int(gap_env).value_or(15000);
            size_t n = in.todo.size();
            int minutes = (int)std::ceil(n * gap / 60000.0);
            if (!ui::ask(parent, u::commas((long long)n) + (n == 1 ? " new card" : " new cards") + " in your eQSL.cc inbox. eQSL.cc asks for at most 4 pictures a minute, so this takes about " +
                                     (minutes < 2 ? Str("a minute") : std::to_string(minutes) + " minutes") + ". You can keep working meanwhile.\n\nDownload them into " + dir + "?"))
                return;
            auto* pd = new ui::ProgressDialog(parent, "Downloading eQSL cards");
            struct R { size_t ok = 0; StrVec bad; bool all = false; std::vector<AdifRecord> got; };
            auto todo = in.todo;
            ui::run_bg<R>([pd, todo, user, pass, dir, gap]() {
                    R r;
                    for (size_t i = 0; i < todo.size() && !pd->cancel; i++) {
                        size_t k = i + 1, t = todo.size();
                        Str who = u::get(todo[i], "CALL");
                        ui::post([pd, k, t, who]() { pd->set_status("Card " + u::commas((long long)k) + " of " + u::commas((long long)t) + ": " + who); pd->set_progress((int64_t)k - 1, (int64_t)t); });
                        Str e = fetch_card(user, pass, todo[i], u::path_join(dir, eqsl_file_name(todo[i])));
                        if (e.empty()) { r.ok++; r.got.push_back(todo[i]); }
                        else r.bad.push_back(who + ": " + e);
                        if (i + 1 < todo.size()) for (int w = 0; w < gap && !pd->cancel; w += 250) Sleep(250);
                    }
                    r.all = !pd->cancel;
                    return r;
                },
                [app, parent, pd, save_since](R r) {
                    pd->finish();
                    if (r.all && r.bad.empty()) save_since();
                    if (Viewer::g_win) Viewer::g_win->reload();
                    Str msg = "Downloaded " + u::commas((long long)r.ok) + (r.ok == 1 ? " card." : " cards.");
                    if (!r.bad.empty()) {
                        msg += "\n\nNot downloaded (" + u::commas((long long)r.bad.size()) + "):";
                        for (size_t i = 0; i < r.bad.size() && i < 8; i++) msg += "\n" + r.bad[i];
                    }
                    // the contacts these cards confirm, not yet marked
                    std::vector<Row> q;
                    for (auto& rec : r.got) {
                        Card c;
                        c.call = u::upper(u::get(rec, "CALL"));
                        c.date = u::get(rec, "QSO_DATE");
                        c.time = (u::get(rec, "TIME_ON") + "0000").substr(0, 4);
                        c.band = u::lower(u::get(rec, "BAND"));
                        if (auto x = logged(app, c)) if (u::get(*x, "eqsl_qsl_rcvd") != "Y") q.push_back(*x);
                    }
                    if (q.empty()) { ui::info(parent, msg); return; }
                    if (!ui::ask(parent, msg + "\n\n" + u::commas((long long)q.size()) + (q.size() == 1 ? " of them matches a contact" : " of them match contacts") +
                                             " in your log not yet marked eQSL received. Mark them now?")) return;
                    std::vector<long long> ids;
                    for (auto& x : q) ids.push_back(u::to_int(u::get(x, "id")).value_or(0));
                    undo::save(app->log->cfg->conn(), *app->log, "log", "mark eQSL received (" + std::to_string(ids.size()) + ")", ids, false, {"eqsl_qsl_rcvd"});
                    app->undo_changed();
                    for (auto id : ids) app->log->update_qso(id, {{"eqsl_qsl_rcvd", "Y"}});
                    app->refresh_log();
                    if (Viewer::g_win) Viewer::g_win->reload();
                },
                [parent, pd](const Str& e) { pd->finish(); ui::error(parent, "eQSL.cc: " + e); });
        },
        [parent, dlg](const Str& e) { dlg->finish(); ui::error(parent, "eQSL.cc: " + e); });
}

// ------------------------------------------------------------------ upload to eQSL.cc
namespace {
Str adif_tag(const Str& name, const Str& v) { return v.empty() ? Str() : "<" + name + ":" + std::to_string(v.size()) + ">" + v + " "; }
Str eqsl_record(const Row& q, const Str& nickname) {
    Str t = u::get(q, "time_on");
    Str r = adif_tag("CALL", u::upper(u::get(q, "call"))) + adif_tag("QSO_DATE", u::get(q, "qso_date")) +
            adif_tag("TIME_ON", t.substr(0, std::min<size_t>(4, t.size()))) + adif_tag("BAND", u::lower(u::get(q, "band"))) +
            adif_tag("MODE", u::upper(u::get(q, "mode"))) + adif_tag("SUBMODE", u::upper(u::get(q, "submode"))) +
            adif_tag("RST_SENT", u::get(q, "rst_sent").substr(0, 8)) + adif_tag("PROP_MODE", u::upper(u::get(q, "prop_mode"))) +
            adif_tag("SAT_NAME", u::get(q, "sat_name").substr(0, 15)) + adif_tag("APP_EQSL_QTH_NICKNAME", nickname);
    return r + "<EOR>\n";
}
struct Sent { int added = 0, total = 0, dupes = 0; Str fatal; StrVec warnings; };
// One upload of several records. The answer says how many were added, and has a line for each one turned away.
Sent post_eqsl(const Str& user, const Str& pass, const Str& records) {
    Sent s;
    Str adif = "OpenLogBook upload to eQSL.cc\n" + adif_tag("ADIF_VER", "3.1.4") + adif_tag("PROGRAMID", APP_NAME) +
               adif_tag("PROGRAMVERSION", APP_VERSION) + adif_tag("EQSL_USER", user) + adif_tag("EQSL_PSWD", pass) + "<EOH>\n" + records;
    const Str b = "----OpenLogBook" + std::to_string(GetTickCount64());
    Str body = "--" + b + "\r\nContent-Disposition: form-data; name=\"Filename\"; filename=\"upload.adi\"\r\n"
               "Content-Type: application/octet-stream\r\n\r\n" + adif + "\r\n--" + b + "--\r\n";
    auto r = http_request("POST", eqsl_base() + "/qslcard/ImportADIF.cfm", body, {"Content-Type: multipart/form-data; boundary=" + b}, 120000);
    if (!r.ok()) { s.fatal = r.error.empty() ? "eQSL.cc answered " + std::to_string(r.status) : r.error; return s; }
    Str text = r.body;
    for (Str tag : {"<br>", "<BR>", "<br/>", "<BR/>", "<br />", "</p>", "</P>"}) text = u::replace_all(text, tag, "\n");
    for (auto& line : u::split(text, '\n')) {
        Str l = strip_tags(line);
        if (l.empty()) continue;
        int a = 0, t = 0;
        if (sscanf(l.c_str(), "Result: %d out of %d records added", &a, &t) == 2) { s.added += a; s.total += t; }
        else if (u::starts(l, "Error:") && s.fatal.empty()) s.fatal = l;
        else if (u::starts(l, "Warning:")) {
            if (u::icontains(l, "Duplicate")) s.dupes++;
            else s.warnings.push_back(l);
        }
    }
    if (s.fatal.empty() && s.total == 0) s.fatal = "eQSL.cc sent no result" + (strip_tags(text).empty() ? Str() : ": " + strip_tags(text).substr(0, 200));
    return s;
}
}  // namespace

// Uploads contacts to eQSL.cc 50 at a time and marks them eQSL sent. A batch that does not go in whole is sent again one
// contact at a time, so only the ones eQSL.cc turned away stay unmarked.
void upload_eqsl(App* app, const Str& which) {
    if (app->log->remote()) { ui::info(app, "This computer uses the log on another computer. Upload to eQSL.cc from that computer."); return; }
    Str user = u::trim(u::get(app->settings, "eqsl_user")), pass = u::get(app->settings, "eqsl_password");
    if (user.empty() || pass.empty()) {
        if (ui::ask(app, "Enter your eQSL.cc username and password in Settings > Online Data (eQSL.cc section) first.\n\nOpen Settings now?"))
            app->open_settings(1);
        return;
    }
    std::vector<long long> ids;
    if (which == "selected") {
        ids = app->selected_ids();
        if (ids.empty()) { ui::info(app, "Highlight one or more contacts in the log first."); return; }
    } else {
        for (auto& r : app->log->conn.query("SELECT id FROM qso WHERE COALESCE(eqsl_qsl_sent,'')<>'Y' ORDER BY qso_date, time_on"))
            ids.push_back(u::to_int(r["id"]).value_or(0));
        if (ids.empty()) { ui::info(app, "Every contact in the log has been sent to eQSL.cc."); return; }
    }
    if (!ui::ask(app, "Upload " + u::commas((long long)ids.size()) + (ids.size() == 1 ? " contact" : " contacts") + " to eQSL.cc as " + user +
                          "?\n\neQSL.cc sends an eQSL card to each station for you.")) return;
    Str nick = u::trim(u::get(app->settings, "eqsl_qth"));
    auto* dlg = new ui::ProgressDialog(app, "Uploading to eQSL.cc");
    struct R { int added = 0, dupes = 0, bad = 0; StrVec errors; Str fatal; };
    LogDB* lg = app->log.get();
    ui::run_bg<R>(
        [dlg, ids, user, pass, nick, lg]() {
            auto conn = lg->new_connection();
            R r;
            auto mark = [&](long long id) { conn->run("UPDATE qso SET eqsl_qsl_sent='Y' WHERE id=?", {id}); };
            const size_t N = 50;
            for (size_t i = 0; i < ids.size() && !dlg->cancel && r.fatal.empty(); i += N) {
                std::vector<std::pair<long long, Row>> batch;
                for (size_t k = i; k < std::min(ids.size(), i + N); k++)
                    if (auto q = conn->one("SELECT * FROM qso WHERE id=?", {ids[k]})) batch.push_back({ids[k], *q});
                if (batch.empty()) continue;
                size_t done = i, total = ids.size();
                ui::post([dlg, done, total]() {
                    dlg->set_progress((int64_t)done, (int64_t)total);
                    dlg->set_status("Sending " + u::commas((long long)done + 1) + " to " + u::commas((long long)std::min(total, done + 50)) +
                                    " of " + u::commas((long long)total));
                });
                Str recs;
                for (auto& [id, q] : batch) recs += eqsl_record(q, nick);
                Sent s = post_eqsl(user, pass, recs);
                if (!s.fatal.empty() && s.total == 0) { r.fatal = s.fatal; break; }
                if (s.fatal.empty() && s.warnings.empty() && s.added + s.dupes >= (int)batch.size()) {
                    for (auto& [id, q] : batch) mark(id);
                    r.added += s.added;
                    r.dupes += s.dupes;
                    continue;
                }
                // some were turned away: which ones? The counts come from the batch: the ones it added come back now as
                // duplicates.
                r.added += s.added;
                r.dupes += s.dupes;
                for (auto& [id, q] : batch) {
                    if (dlg->cancel) break;
                    Sent one = post_eqsl(user, pass, eqsl_record(q, nick));
                    if (one.added > 0 || one.dupes > 0) mark(id);
                    else {
                        r.bad++;
                        Str why = !one.warnings.empty() ? one.warnings[0] : !one.fatal.empty() ? one.fatal : Str("not added");
                        r.errors.push_back(u::get(q, "call") + " " + fmt_date(u::get(q, "qso_date")) + ": " + why);
                        if (!one.fatal.empty() && u::icontains(one.fatal, "eQSL_Pswd") && !u::icontains(one.fatal, "for date")) { r.fatal = one.fatal; break; }
                    }
                }
            }
            return r;
        },
        [app, dlg](R r) {
            dlg->finish();
            app->refresh_log();
            Str msg = "Added to eQSL.cc: " + u::commas((long long)r.added) + "\nAlready there: " + u::commas((long long)r.dupes) +
                      "\nNot added: " + u::commas((long long)r.bad);
            if (!r.fatal.empty()) msg = "eQSL.cc stopped the upload: " + r.fatal + "\n\n" + msg;
            for (size_t i = 0; i < r.errors.size() && i < 12; i++) msg += (i ? "\n" : "\n\n") + r.errors[i];
            if (r.errors.size() > 12) msg += "\n... and " + u::commas((long long)r.errors.size() - 12) + " more";
            ui::info(app, msg, "eQSL.cc upload");
        },
        [app, dlg](const Str& e) { dlg->finish(); ui::error(app, "eQSL.cc: " + e); });
}
