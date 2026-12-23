// Contest > Contest calendar: the contests of the modules in the contest folder, for the next 12 months. The list is made only
// when asked for, kept as contest\Contest calendar.csv, and shown from that file.
#include "app.h"
#include "util.h"
#include <algorithm>
#include <set>
using namespace ui;

namespace {
struct Line { Str name, file, due; int64_t start = 0, end = 0; };

u::DT local_of(int64_t t) {   // with the summer time of that date
    u::DT d = u::from_epoch(t);
    SYSTEMTIME a{(WORD)d.year, (WORD)d.mon, 0, (WORD)d.day, (WORD)d.hour, (WORD)d.min, (WORD)d.sec, 0}, b{};
    if (!SystemTimeToTzSpecificLocalTime(nullptr, &a, &b)) return d;
    d.year = b.wYear; d.mon = b.wMonth; d.day = b.wDay; d.hour = b.wHour; d.min = b.wMinute; d.sec = b.wSecond;
    return d;
}
Str shown(const u::DT& d) { return u::strftime_dt(d, "%Y-%m-%d %a %H:%M"); }
Str stamp(int64_t t) { return u::strftime_dt(u::from_epoch(t), "%Y-%m-%d %H:%M"); }
int64_t from_stamp(const Str& s) {   // "2027-01-09 18:00"
    if (s.size() < 16) return 0;
    u::DT d;
    d.year = atoi(s.substr(0, 4).c_str()); d.mon = atoi(s.substr(5, 2).c_str()); d.day = atoi(s.substr(8, 2).c_str());
    d.hour = atoi(s.substr(11, 2).c_str()); d.min = atoi(s.substr(14, 2).c_str());
    return u::to_epoch(d);
}
Str cell(const Str& s) { return s.find_first_of(",\"\n") == Str::npos ? s : "\"" + u::replace_all(s, "\"", "\"\"") + "\""; }
StrVec cells(const Str& l) {
    StrVec v{""};
    bool in = false;
    for (size_t i = 0; i < l.size(); i++) {
        if (l[i] == '"') { if (in && i + 1 < l.size() && l[i + 1] == '"') { v.back() += '"'; i++; } else in = !in; }
        else if (l[i] == ',' && !in) v.push_back("");
        else v.back() += l[i];
    }
    return v;
}
const char* HEAD = "Contest,Starts (UTC),Ends (UTC),Starts (local),Ends (local),Logs due,Module";

void make_calendar() {   // throws
    const int64_t now = u::to_epoch(u::utc_now());
    u::DT to = u::utc_now();
    to.year++;
    if (to.mon == 2 && to.day == 29) to.day = 28;
    const int64_t until = u::to_epoch(to);
    std::vector<Line> dated;
    std::map<Str, Str> none;   // module -> why it is not in the list
    std::set<Str> listed;
    for (int y = to.year - 1; y <= to.year; y++)
        for (auto& d : contest_dates(y)) {
            if (d.start && d.end > now && d.start < until) { dated.push_back({d.name, d.file, d.due, d.start, d.end}); listed.insert(d.file); }
            else if (!d.start) none[d.file] = d.due;
        }
    std::stable_sort(dated.begin(), dated.end(), [](const Line& a, const Line& b) { return a.start < b.start; });
    Str o = "\xEF\xBB\xBF" + Str(HEAD) + "\r\n";
    for (auto& l : dated) {
        const int64_t e = l.end + 1;   // 05:59:59 is shown as 06:00
        auto loc = [](int64_t t) { return u::strftime_dt(local_of(t), "%Y-%m-%d %H:%M"); };
        o += cell(l.name) + "," + stamp(l.start) + "," + stamp(e) + "," + loc(l.start) + "," + loc(e) + "," + cell(l.due) + "," + cell(l.file) + "\r\n";
    }
    for (auto& [f, why] : none) if (!listed.count(f)) o += cell(u::stem(f)) + ",,,,," + cell(why) + "," + cell(f) + "\r\n";
    if (dated.empty() && none.empty()) throw std::runtime_error("There are no contest modules in the contest folder yet.\n\nContest > Get contest modules opens the page with them.");
    if (!u::write_file(contest_calendar_path(), o))
        throw std::runtime_error("The calendar cannot be saved. If it is open in another program, close it there.\n" + contest_calendar_path());
}

class CalendarWindow;
CalendarWindow* g_cal = nullptr;
class CalendarWindow : public Window {
public:
    explicit CalendarWindow(App* app) : app_(app) {
        create("Contest calendar", 1150, 640, app, true, false, 760, 320);
        root.margin = S(10);
        root.vgap = S(6);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        head_ = label("", f_bold, SS_ENDELLIPSIS);
        root.add(head_, 0, 0, S(600), line_h(f_bold) + S(2), EW);
        list_.attach(this, listview(LVS_SINGLESEL));
        list_.columns({"Contest", "Starts (UTC)", "Ends (UTC)", "Starts (local)", "Ends (local)", "Logs due", "When"}, {276, 146, 146, 146, 146, 116, 110});
        list_.on_dblclick = [this]() { open_selected(); };
        list_.row_color = [this](int r) {
            const Line& l = lines_[(size_t)list_.id(r)];
            const int64_t now = u::to_epoch(u::utc_now());
            return !l.start || l.end <= now ? RGB(0x70, 0x70, 0x70) : l.start <= now ? RGB(0x1b, 0x5e, 0x20) : CLR_DEFAULT;
        };
        root.add(list_.hwnd, 1, 0, S(700), S(300), NSEW);
        root.add(label("Double-click a contest to open it.", f_small), 2, 0, S(400), line_h(f_small), EW);
        HMENU bar = CreateMenu(), m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 101, L"Create again\tF5");
        AppendMenuW(m, MF_STRING, 102, L"Open the highlighted contest");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, 103, L"Close");
        AppendMenuW(bar, MF_POPUP, (UINT_PTR)m, L"File");
        SetMenu(hwnd, bar);
        on_menu(101, [this]() { again(); });
        on_menu(102, [this]() { open_selected(); });
        on_menu(103, [this]() { close(); });
        on_destroy = []() { g_cal = nullptr; };
        set_timer(60000, [this]() { fill(); });
        destroy_later();
        load();
        show();
        SetFocus(list_.hwnd);
    }
    bool pre_translate(MSG& m) override {
        if (m.message == WM_KEYDOWN && m.wParam == VK_F5) { again(); return true; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_RETURN) { open_selected(); return true; }
        return false;
    }
    void load() {
        lines_.clear();
        Str text;
        u::read_file(contest_calendar_path(), text);
        bool first = true;
        for (auto& l : u::split(u::replace_all(text, "\r", ""), '\n', true)) {
            if (first) { first = false; continue; }
            StrVec c = cells(l);
            if (c.size() < 7) continue;
            lines_.push_back({c[0], c[6], c[5], from_stamp(c[1]), from_stamp(c[2])});
        }
        made_ = u::file_mtime(contest_calendar_path());
        fill();
    }

private:
    App* app_;
    HWND head_;
    ListView list_;
    std::vector<Line> lines_;
    int64_t made_ = 0;
    void fill() {
        const int64_t now = u::to_epoch(u::utc_now());
        std::vector<StrVec> rows;
        std::vector<long long> ids;
        int n = 0;
        auto sel = list_.selected_ids();
        for (size_t i = 0; i < lines_.size(); i++) {
            const Line& l = lines_[i];
            ids.push_back((long long)i);
            if (!l.start) { rows.push_back({l.name, "", "", "", "", "", l.due}); continue; }
            n++;
            const int64_t left = l.start - now;
            Str when = l.end <= now ? Str("over") : left <= 0 ? Str("ON NOW") : left < 86400 ? "in " + std::to_string(left / 3600) + " h " + std::to_string(left % 3600 / 60) + " min"
                       : left < 2 * 86400 ? Str("in 1 day") : "in " + std::to_string(left / 86400) + " days";
            rows.push_back({l.name, shown(u::from_epoch(l.start)), shown(u::from_epoch(l.end)), shown(local_of(l.start)), shown(local_of(l.end)), l.due, when});
        }
        list_.set_rows(rows, ids);
        list_.resort();
        if (!sel.empty()) list_.select_ids(std::set<long long>(sel.begin(), sel.end()));
        set_text(head_, std::to_string(n) + (n == 1 ? " event" : " events") + " of the contest modules you have, for the 12 months from " +
                            u::strftime_dt(local_of(made_), "%Y-%m-%d") + ", when this list was created");
    }
    void again() {
        try { make_calendar(); } catch (std::exception& e) { warn(this, e.what()); return; }
        load();
    }
    void open_selected() {
        auto s = list_.selected_ids();
        if (s.empty()) { info(this, "Highlight a contest first."); return; }
        const Str f = lines_[(size_t)s[0]].file;
        if (!u::file_exists(u::path_join(u::dirname(contest_calendar_path()), f))) { warn(this, f + " is no longer in the contest folder. File > Create again makes the list new."); return; }
        app_->open_contest(f);
    }
};
}  // namespace

void contest_calendar(App* app, bool create) {
    if (!create && !u::file_exists(contest_calendar_path())) {
        if (!ask(app, "No contest calendar has been created yet. Create it now?")) return;
        create = true;
    }
    if (create) {
        HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
        try { make_calendar(); } catch (std::exception& e) { SetCursor(old); warn(app, e.what()); return; }
        SetCursor(old);
        app->status("Contest calendar saved as " + contest_calendar_path());
    }
    if (g_cal && g_cal->hwnd) {
        g_cal->load();
        ShowWindow(g_cal->hwnd, SW_RESTORE);
        SetForegroundWindow(g_cal->hwnd);
    } else g_cal = new CalendarWindow(app);
}
