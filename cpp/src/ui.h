// Small Win32 toolkit: windows, controls, a Tk-like grid layout, colour themes, list views, dialogs,
// and running work on background threads with results posted back to the UI thread.
#pragma once
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <commctrl.h>
#include <richedit.h>
#include "util.h"
#include <thread>
#include <atomic>

namespace ui {
extern HINSTANCE hinst;
extern HFONT f_normal, f_bold, f_small, f_small_bold, f_mono, f_mono_bold, f_mono_big, f_call, f_call_low, f_hdr, f_mono_small;
int S(int px);                       // scale 96-dpi pixels to the screen
int char_w(HFONT f = nullptr);       // average character width
int line_h(HFONT f = nullptr);       // text line height

// ---------- colours / themes ----------
COLORREF hex(const Str& s);
COLORREF mix(COLORREF a, COLORREF b, double t);
HBRUSH brush(COLORREF c);            // cached solid brushes
struct Theme {
    Str name;
    COLORREF bg, acc, dark, light, btn, odd, head, text, box;   // box: behind what is typed or listed
    bool night = false;                                         // the dark version of the scheme
};
extern Theme theme;
const std::vector<std::pair<Str, std::pair<Str, Str>>>& color_schemes();
void set_theme(const Str& name, bool night = false);     // recolours every open window
COLORREF ink(COLORREF c);            // a text or line color chosen for the light version, for the present one
COLORREF paper(COLORREF c);          // the same for a pale background
struct DayColors {                   // while this exists, colors are those of the light version (for what is printed)
    bool was = theme.night;
    DayColors(bool on = true) { if (on) theme.night = false; }
    ~DayColors() { theme.night = was; }
};
void rich_paper(HWND h, COLORREF day);   // the background of a rich text box
// night.cpp: the dark version of what Windows draws
void night_menus(bool on);
void night_title(HWND h);
void night_control(HWND h);
void night_group(HWND h, HDC dc);
bool night_message(HWND h, UINT m, WPARAM wp, LPARAM lp, LRESULT& out);
RECT usable_area(HWND h);            // the screen a window is on, less the taskbar (also an auto-hiding one)

// ---------- threads ----------
void init(HINSTANCE h);
void post(std::function<void()> fn);   // run on the UI thread
template <class R>
void run_bg(std::function<R()> work, std::function<void(R)> done, std::function<void(const Str&)> fail = nullptr);
int message_loop();
bool translate(MSG& m);                           // Tab, Enter, Esc and shortcuts: true = dealt with
extern std::function<bool(MSG&)> first_look;      // sees every key before the window it is for: true = done with it
extern std::function<bool(MSG&)> other_windows;   // the same for windows that are not ours (contest modules)

class Window;
// ---------- grid layout ----------
enum Sticky { W_ = 1, E_ = 2, N_ = 4, S_ = 8, EW = 3, NS = 12, NSEW = 15 };
struct Pad { int l = 0, t = 0, r = 0, b = 0; };
class Grid;
struct Item {
    HWND hwnd = nullptr;          // control (or the frame of a group box)
    Grid* sub = nullptr;          // nested grid
    int r = 0, c = 0, rs = 1, cs = 1;
    int pw = 0, ph = 0;           // preferred size, screen pixels
    int sticky = W_;
    Pad pad;
    bool group = false;           // hwnd is a group box drawn around sub
};
class Grid {
public:
    ~Grid();
    Item& add(HWND h, int r, int c, int pw, int ph, int sticky = W_, int cs = 1, int rs = 1, Pad pad = {});
    Grid* add_grid(int r, int c, int sticky = NSEW, int cs = 1, int rs = 1, Pad pad = {});
    Grid* add_group(HWND frame, int r, int c, int sticky = NSEW, int cs = 1, int rs = 1, Pad pad = {});
    void col_weight(int c, int w) { cw_[c] = w; }
    void row_weight(int r, int w) { rw_[r] = w; }
    SIZE measure();
    void place(RECT rc, HDWP& dwp);
    void clear();                 // forget the items (their controls stay)
    void show(bool on);
    void enable(bool on);
    void controls(std::vector<HWND>& out) const;
    std::vector<Item> items;
    int margin = 0;
    int hgap = 0, vgap = 0;
    std::function<void(int)> before_place;   // may change the sizes wanted, knowing the height there is
    int give = 0;                 // too little width: up to this much comes off each column that does not grow
    int equal = 0, equal_w = 0;   // so many columns of the same width, whatever is in them, and the least they are together
    bool halves = false;          // columns 0 and 1 share the width equally, whatever is in them
private:
    void sizes(std::vector<int>& cols, std::vector<int>& rows);
    std::map<int, int> cw_, rw_;
};

// ---------- windows ----------
struct ColorOverride { COLORREF bg, fg; bool has_bg; };

class Window {
public:
    Window() {}
    virtual ~Window();
    Window(const Window&) = delete;
    // Top-level window. owner disables nothing unless run_modal() is used.
    void create(const Str& title, int w, int h, Window* owner = nullptr, bool resizable = true,
                bool dialog = false, int minw = 0, int minh = 0);
    int run_modal();                  // disables the owner until close(); returns result
    void close(int result = 0);
    void show(int cmd = SW_SHOW);
    void center_on(Window* other);
    void set_title(const Str& t);
    void relayout();
    void destroy_later();             // delete this C++ object after the window is gone
    static Window* from(HWND h);

    // control factories (parent = this window); return HWND, ids assigned automatically
    HWND label(const Str& text, HFONT f = nullptr, DWORD extra = 0);
    HWND edit(const Str& text = "", DWORD extra = 0, HFONT f = nullptr);
    HWND memo(const Str& text = "", bool readonly = false, HFONT f = nullptr);
    HWND rich();                       // RichEdit, read-only
    HWND button(const Str& text, std::function<void()> fn, bool big = false);
    HWND check(const Str& text, bool on = false, std::function<void()> fn = nullptr);
    HWND combo(const StrVec& values, bool editable, const Str& value = "", std::function<void()> on_change = nullptr);
    HWND group(const Str& text);
    HWND progress();
    HWND listview(DWORD extra = 0);
    HWND listbox(HFONT f = nullptr);
    HWND tabs(const StrVec& names, std::function<void(int)> on_change);
    HWND separator();

    void on_command(HWND ctl, std::function<void(int code)> fn) { cmd_[GetDlgCtrlID(ctl)] = fn; }
    void on_notify(HWND ctl, std::function<LRESULT(NMHDR*)> fn) { notify_[GetDlgCtrlID(ctl)] = fn; }
    void on_menu(int id, std::function<void()> fn) { menu_[id] = fn; }
    void color(HWND ctl, COLORREF fg, std::optional<COLORREF> bg = std::nullopt);
    void uncolor(HWND ctl) { colors_.erase(ctl); InvalidateRect(ctl, nullptr, TRUE); }
    int set_timer(int ms, std::function<void()> fn);   // repeating
    int after(int ms, std::function<void()> fn);        // one-shot, returns timer id
    void kill_timer(int id);

    std::function<bool()> on_close;     // return false to keep the window open
    std::function<void()> on_enter;     // Enter in a dialog (IDOK)
    std::function<void()> on_destroy;
    std::function<void()> on_theme;     // the colors changed: write colored text again
    Grid root;
    HWND hwnd = nullptr;
    int result = 0;
    bool modal_done = false;
    bool fitted_ = false;             // moved/shrunk onto the screen at its first show
    void fit_on_screen();             // whole window on its screen, with room for the taskbar
    int minw_ = 0, minh_ = 0;
    std::set<HWND> big_buttons;

    virtual bool pre_translate(MSG&) { return false; }
    virtual LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
protected:
    HWND make(const wchar_t* cls, const Str& text, DWORD style, DWORD ex = 0, HFONT f = nullptr);
    std::map<int, std::function<void(int)>> cmd_;
    std::map<int, std::function<LRESULT(NMHDR*)>> notify_;
    std::map<int, std::function<void()>> menu_;
    std::map<HWND, ColorOverride> colors_;
    std::vector<HWND> groups_;   // group boxes, kept below their contents in z-order
    std::map<int, std::pair<bool, std::function<void()>>> timers_;
    int next_id_ = 1000, next_timer_ = 1;
    Window* owner_ = nullptr;
    bool delete_on_destroy_ = false;
    friend int message_loop();
    friend class ProgressDialog;
};

// ---------- control helpers ----------
Str text(HWND h);
void set_text(HWND h, const Str& s);       // no-op if unchanged (keeps caret)
bool checked(HWND h);
void set_check(HWND h, bool on);
void set_combo_values(HWND cb, const StrVec& v);
Str combo_text(HWND cb);
void set_combo(HWND cb, const Str& v);     // select or set text
void enable(HWND h, bool on);
int edit_w(int chars, HFONT f = nullptr);  // preferred width of an entry with `chars` characters
int edit_h(HFONT f = nullptr);
int text_w(const Str& s, HFONT f = nullptr);
int button_w(const Str& s);
int button_h();

// ---------- list view (virtual) ----------
class ListView {
public:
    void attach(Window* parent, HWND lv);
    void columns(const StrVec& heads, const std::vector<int>& widths);   // widths in 96-dpi px
    void set_rows(std::vector<StrVec> rows, std::vector<long long> ids = {});
    void set_cell(int row, int col, const Str& s);
    int count() const { return (int)rows_.size(); }
    std::vector<int> selected() const;            // row indices
    std::vector<long long> selected_ids() const;
    void select(const std::vector<int>& idx, bool ensure_visible = true);
    void select_ids(const std::set<long long>& ids);
    void resort();                                // after set_rows: sort again by the heading last clicked
    const StrVec& row(int i) const { return rows_[i]; }
    long long id(int i) const { return i < (int)ids_.size() ? ids_[i] : i; }
    std::function<void()> on_dblclick;
    std::function<void(int row)> on_click;         // plain left click on a row
    std::function<void(int x, int y)> on_rclick;
    std::function<void(int vk)> on_key;
    std::function<COLORREF(int row)> row_color;    // text colour override (CLR_DEFAULT = none)
    std::function<COLORREF(int row)> row_bg;       // background colour override (CLR_DEFAULT = none)
    POINT click_pt{};                              // where the last click or double click was, in the list
    bool zebra = true;
    bool sortable = true;
    std::map<int, int> then_by;    // column -> cell that settles ties (may be a hidden extra cell): date -> time
    HWND hwnd = nullptr;
private:
    LRESULT notify(NMHDR* h);
    void sort_by(int col);
    std::vector<StrVec> rows_;
    std::vector<long long> ids_;
    std::map<int, bool> rev_;
    int sort_col_ = -1;
};

// ---------- dialogs ----------
void info(Window* parent, const Str& msg, const Str& title = "OpenLogBook");
void warn(Window* parent, const Str& msg, const Str& title = "OpenLogBook");
void error(Window* parent, const Str& msg, const Str& title = "OpenLogBook");
bool ask(Window* parent, const Str& msg, const Str& title = "OpenLogBook");
Str open_file(Window* parent, const Str& title, const Str& filter, const Str& initdir = "");   // filter "ADIF|*.adi;*.adif|All|*.*"
Str save_file(Window* parent, const Str& title, const Str& filter, const Str& def_ext, const Str& initial_name = "",
              const Str& initdir = "");
Str pick_folder(Window* parent, const Str& title, const Str& initdir = "");

class ProgressDialog : public Window {
public:
    ProgressDialog(Window* parent, const Str& title, bool cancellable = true);
    void set_status(const Str& s);
    void set_progress(int64_t done, int64_t total);
    void finish();      // close + delete
    std::atomic<bool> cancel{false};
private:
    HWND msg_ = nullptr, bar_ = nullptr;
    bool marquee_ = true;
};

// ---------- implementation of templates ----------
template <class R>
void run_bg(std::function<R()> work, std::function<void(R)> done, std::function<void(const Str&)> fail) {
    std::thread([work, done, fail]() {
        try {
            R r = work();
            if (done) post([done, r]() { done(r); });
        } catch (std::exception& e) {
            Str m = e.what();
            if (fail) post([fail, m]() { fail(m); });
            else post([m]() { error(nullptr, m); });
        } catch (...) {
            if (fail) post([fail]() { fail("unknown error"); });
        }
    }).detach();
}
}  // namespace ui
