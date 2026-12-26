// Contest menu: the modules in the contest folder beside the program, and what they can ask of it (contest_api.h).
#include "app.h"
#include "adif.h"
#include "lan.h"
#include "mapview.h"
#include "undo.h"
#include "../contest/shared/contest_api.h"
#include <algorithm>

namespace {
struct Module {
    OlbHost host{};   // first: the pointer a module passes back is this Module
    Str file;
    const OlbContest* m = nullptr;
    std::map<Str, std::unique_ptr<LogDB>> logs;
};
App* g_app = nullptr;
std::vector<std::unique_ptr<Module>> g_mods;   // loaded ones; they stay loaded until the program ends

Str contest_dir() { return u::path_join(u::app_dir(), "contest"); }
StrVec module_files() {
    StrVec v;
    for (auto& f : u::list_dir(contest_dir(), "*.dll")) if (u::ends(u::lower(f), ".dll")) v.push_back(f);
    std::sort(v.begin(), v.end(), [](const Str& a, const Str& b) { return u::lower(a) < u::lower(b); });
    return v;
}

// text a module keeps in its file, read without running anything in it. GROUP: the submenu it belongs in ("State QSO Parties").
Str module_text(const Str& file, const wchar_t* what) {
    Str t;
    HMODULE h = LoadLibraryExW(u::W(u::path_join(contest_dir(), file)).c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!h) return t;
    if (HRSRC r = FindResourceW(h, what, MAKEINTRESOURCEW(10)))
        if (HGLOBAL g = LoadResource(h, r)) if (auto* p = (const char*)LockResource(g)) t.assign(p, SizeofResource(h, r));
    FreeLibrary(h);
    return t;
}
Str module_group(const Str& file) {
    static std::map<Str, Str> seen;   // by file, size and date
    const Str path = u::path_join(contest_dir(), file);
    WIN32_FILE_ATTRIBUTE_DATA d{};
    GetFileAttributesExW(u::W(path).c_str(), GetFileExInfoStandard, &d);
    const Str key = file + u::fmt("|%lu|%lu|%lu", d.nFileSizeLow, d.ftLastWriteTime.dwHighDateTime, d.ftLastWriteTime.dwLowDateTime);
    auto it = seen.find(key);
    return it != seen.end() ? it->second : seen[key] = u::trim(module_text(file, L"GROUP").c_str());
}

Json row_json(const Row& q) {   // empty fields are left out
    Json j = Json::object();
    for (auto& [k, v] : q) if (!v.empty()) j[k] = v;
    return j;
}
Json rows_json(const std::vector<Row>& v) {
    Json j = Json::array();
    for (auto& q : v) j.push(row_json(q));
    return j;
}
Row json_row(const Json& j) {
    Row q;
    for (auto& [k, v] : j.o) q[k] = v.str();
    return q;
}
std::vector<Row> json_rows(const Json& j) {
    std::vector<Row> v;
    for (auto& x : j.a) v.push_back(json_row(x));
    return v;
}
void send(Module* mod, const Json& j) { if (mod->m) mod->m->event(j.dump().c_str()); }

const std::set<Str> STATION = {"station_callsign", "my_name", "my_state", "my_gridsquare", "tx_pwr", "op_initials"};
bool secret(const Str& k) { return u::contains(k, "pass") || u::contains(k, "key") || u::contains(k, "token"); }
bool own_setting(const Str& prefix, const Str& k) { return prefix.size() >= 3 && prefix.back() == '_' && u::starts(k, prefix) && !secret(k); }

LogDB& contest_log(Module* mod, const Str& name) {
    auto it = mod->logs.find(name);
    if (it == mod->logs.end()) throw std::runtime_error("The contest log " + name + " is not open.");
    return *it->second;
}

// one request; the result is text. Throws for an error.
bool request(Module* mod, const Str& op, const Json& a, Str& out) {
    App* app = g_app;
    auto& s = app->settings;
    const Str name = a["log"].str();
    const long long id = u::to_int(a["id"].str()).value_or(0);
    Json r = Json::object();
    if (op == "app") { r["name"] = APP_NAME; r["version"] = APP_VERSION; }
    else if (op == "settings") {
        for (auto& [k, v] : s) if (STATION.count(k) || own_setting(a["prefix"].str(), k)) r[k] = v;
    } else if (op == "set_settings") {
        Settings v;
        for (auto& [k, x] : a["values"].o) {
            if (k != "op_initials" && !own_setting(a["prefix"].str(), k)) throw std::runtime_error("Not a setting of this contest: " + k);
            v[k] = x.str();
        }
        for (auto& [k, x] : v) s[k] = x;
        app->log->set_settings(v);
        if (v.count("op_initials")) app->initials_changed();
        else app->contest_event("settings");
    } else if (op == "form") r["value"] = app->form_value(a["key"].str());
    else if (op == "status") app->status(a["text"].str());
    else if (op == "previous") r = rows_json(app->log->previous_qsos(a["call"].str()));
    else if (op == "country") {
        if (auto e = app->resolver->resolve(a["call"].str())) { r["country"] = e->country; r["dxcc"] = e->dxcc; r["cont"] = e->cont; r["prefix"] = e->prefix; }
    } else if (op == "lookup") {
        auto lk = app->lookup;
        auto qz = app->qrz;   // a lookup still running keeps it
        const Str call = a["call"].str(), grid = u::get(s, "my_gridsquare");
        auto done = [mod, id](Row x) {
            Json e = Json::object();
            e["event"] = "reply"; e["id"] = id; e["row"] = row_json(x);
            send(mod, e);
        };
        ui::run_bg<Row>([lk, qz, call, grid]() { StrVec e; return lk ? lk->lookup(call, grid, e) : Row(); }, done, [done](const Str&) { done({}); });
    } else if (op == "map") app->get_map()->plot_qsos(json_rows(a["rows"]), a["title"].str());
    else if (op == "outline") {
        for (auto& ring : map_feature_rings(a["name"].str())) {
            if (!out.empty()) out += ';';
            bool first = true;
            for (auto& p : ring) { out += u::fmt(first ? "%.9g %.9g" : " %.9g %.9g", (double)p.first, (double)p.second); first = false; }
        }
        return true;
    } else if (op == "net") { r["remote"] = app->log->remote(); r["online"] = !app->log->remote() || lan::client_online(); }
    else if (op == "log_open") {
        const Str path = lan::contest_path(name), cfg = app->log->cfg->path;
        if (path.empty()) throw std::runtime_error("Not a name for a contest log: " + name);
        if (app->log->remote()) mod->logs[name] = std::make_unique<LogDB>([name]() { return lan::client_link(name); }, cfg);
        else {
            mod->logs[name] = std::make_unique<LogDB>(path, cfg);
            if (lan::server_running()) lan::server_watch(name);
        }
    } else if (op == "log_close") mod->logs.erase(name);
    else if (op == "log_rows") r = rows_json(contest_log(mod, name).search("", 0));
    else if (op == "log_get") {
        auto q = contest_log(mod, name).get_qso(id);
        r = q ? row_json(*q) : Json();
    } else if (op == "log_add") contest_log(mod, name).add_qso(json_row(a["row"]));
    else if (op == "log_update") {
        LogDB& l = contest_log(mod, name);
        undo::save(app->log->cfg->conn(), l, name, a["label"].str(), {id}, false);
        l.update_qso(id, json_row(a["row"]));
    } else if (op == "log_delete") {
        LogDB& l = contest_log(mod, name);
        std::vector<long long> ids;
        for (auto& x : a["ids"].a) ids.push_back(u::to_int(x.str()).value_or(0));
        undo::save(app->log->cfg->conn(), l, name, a["label"].str(), ids, true);
        l.delete_qsos(ids);
    } else if (op == "log_undo") r["label"] = undo::undo_last(app->log->cfg->conn(), contest_log(mod, name), name);
    else if (op == "log_undo_label") r["label"] = undo::last(app->log->cfg->conn(), name);
    else if (op == "export_adif") export_adif(json_rows(a["rows"]), a["path"].str());
    else if (op == "copy_main") {
        auto rows = json_rows(a["rows"]);
        for (auto& q : rows) {
            for (const char* k : {"id", "created", "updated"}) q.erase(k);
            no_qsl_yet(q);
        }
        LogDB* main = app->log.get();
        ui::run_bg<ImportResult>([main, rows]() mutable { return import_qsos(*main, rows, true); },
            [mod, id, app](ImportResult x) {
                Json e = Json::object();
                e["event"] = "reply"; e["id"] = id; e["added"] = x.added; e["dupes"] = x.dupes;
                app->refresh_log();
                send(mod, e);
            },
            [mod, id](const Str& m) {
                Json e = Json::object();
                e["event"] = "reply"; e["id"] = id; e["error"] = m;
                send(mod, e);
            });
    } else return false;
    out = r.dump();
    return true;
}
int host_call(const OlbHost* self, const char* op, const char* args, OlbOut out, void* ctx) {
    Str text;
    int rc = OLB_OK;
    try {   // nothing may be thrown into the module
        bool ok = true;
        Json a = Json::parse(args ? args : "{}", &ok);
        if (!ok) throw std::runtime_error("The contest module sent something OpenLogBook cannot read.");
        if (!request((Module*)self, op, a, text)) { rc = OLB_UNKNOWN; text = Str("This OpenLogBook does not know \"") + op + "\"."; }
    } catch (DbOffline& e) { rc = OLB_OFFLINE; text = e.what(); }
    catch (std::exception& e) { rc = OLB_ERROR; text = e.what(); }
    catch (...) { rc = OLB_ERROR; text = "unknown error"; }
    if (out) out(ctx, text.data(), text.size());
    return rc;
}
}  // namespace

std::vector<std::pair<Str, Str>> contest_guides() {   // each module's topics for the User's Guide
    std::vector<std::pair<Str, Str>> v;
    for (auto& f : module_files()) {
        Str t = module_text(f, L"GUIDE");
        if (!t.empty()) v.push_back({module_group(f), t});
    }
    return v;
}

void no_qsl_yet(Row& q) { for (auto k : {"qsl_sent", "qsl_rcvd"}) if (u::trim(u::get(q, k)).empty()) q[k] = "N"; }

// The dates come from the modules themselves (olb_dates in contest_api.h); a module that is not open is let go again.
Str contest_calendar_path() { return u::path_join(contest_dir(), "Contest calendar.csv"); }
std::vector<ContestDate> contest_dates(int year) {
    std::vector<ContestDate> v;
    for (auto& f : module_files()) {
        ContestDate d;
        d.name = u::stem(f);
        d.file = f;
        HMODULE h = LoadLibraryExW(u::W(u::path_join(contest_dir(), f)).c_str(), nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        auto fn = h ? (OlbDatesFn)(void*)GetProcAddress(h, "olb_dates") : nullptr;
        const size_t before = v.size();
        if (fn) {
            Str text;
            fn(year, [](void* c, const char* p, size_t n) { ((Str*)c)->assign(p, n); }, &text);
            const Json j = Json::parse(text);
            for (auto& x : j.a) {
                ContestDate e = d;
                if (!x["name"].str().empty()) e.name = x["name"].str();
                e.start = (int64_t)x["start"].num();
                e.end = (int64_t)x["end"].num();
                e.due = x["due"].str();
                if (e.start > 0) v.push_back(e);
            }
        }
        if (v.size() == before) {
            d.due = !h ? "the module could not be read" : fn ? "date not announced yet" : "update this module to see its dates";
            v.push_back(d);
        }
        if (h) FreeLibrary(h);
    }
    return v;
}

void App::fill_contest_menu() {   // each time it opens, so a module copied in is there at once
    while (GetMenuItemCount(contest_menu_) > 0) DeleteMenu(contest_menu_, 0, MF_BYPOSITION);   // submenus go with it
    StrVec files = module_files();
    if (files.size() > 90) files.resize(90);
    std::map<Str, HMENU> groups;
    std::map<Str, int> sizes;
    for (auto& f : files) sizes[module_group(f)]++;
    for (size_t i = 0; i < files.size(); i++) {
        const Str f = files[i], group = module_group(f);
        HMENU m = contest_menu_;
        if (!group.empty()) {
            auto& g = groups[group];
            if (!g) g = CreatePopupMenu();
            m = g;
        }
        // a long submenu has two columns, so it fits on a small screen
        const int n = GetMenuItemCount(m), all = sizes[group];
        const UINT next_column = !group.empty() && all > 20 && n == (all + 1) / 2 ? MF_MENUBARBREAK : 0;
        AppendMenuW(m, MF_STRING | next_column, M_CONTEST + i, u::W(u::replace_all(u::stem(f), "&", "&&") + "...").c_str());
        on_menu(M_CONTEST + (int)i, [this, f]() { open_contest(f); });
    }
    for (auto& [name, m] : groups) AppendMenuW(contest_menu_, MF_POPUP, (UINT_PTR)m, u::W(u::replace_all(name, "&", "&&")).c_str());
    if (files.empty()) AppendMenuW(contest_menu_, MF_STRING | MF_GRAYED, M_CONTEST + 99, L"(no contest modules installed)");
    AppendMenuW(contest_menu_, MF_SEPARATOR, 0, nullptr);
    HMENU cal = CreatePopupMenu();
    AppendMenuW(cal, MF_STRING, M_CALENDAR_NEW, L"Create calendar");
    AppendMenuW(cal, MF_STRING, M_CALENDAR_SHOW, L"Display calendar...");
    AppendMenuW(contest_menu_, MF_POPUP, (UINT_PTR)cal, L"Contest calendar");
    AppendMenuW(contest_menu_, MF_STRING, M_CONTEST_WEB, L"Get contest modules (web page)");
    AppendMenuW(contest_menu_, MF_STRING, M_CONTEST_FOLDER, L"Open the contest folder");
}
void App::contest_menu_actions() {
    on_menu(M_CALENDAR_NEW, [this]() { contest_calendar(this, true); });
    on_menu(M_CALENDAR_SHOW, [this]() { contest_calendar(this, false); });
    on_menu(M_CONTEST_WEB, []() { u::open_shell("https://github.com/AD8MP/OpenLogBook/releases"); });
    on_menu(M_CONTEST_FOLDER, [this]() {
        if (!u::make_dirs(contest_dir())) { ui::error(this, "The folder cannot be made:\n" + contest_dir()); return; }
        u::open_shell(contest_dir());
    });
    ui::other_windows = [](MSG& m) {   // Tab, Enter, Esc and shortcuts in the modules' windows
        for (auto& x : g_mods) if (x->m && x->m->translate(&m)) return true;
        return false;
    };
}
void App::open_contest(const Str& file) {
    g_app = this;
    for (auto& x : g_mods) if (u::lower(x->file) == u::lower(file)) { x->m->open(); return; }
    const Str name = u::stem(file);
    // its own folder is not searched for other files
    HMODULE h = LoadLibraryExW(u::W(u::path_join(contest_dir(), file)).c_str(), nullptr,
                               LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!h) {
        ui::error(this, name + " could not be opened (Windows error " + std::to_string(GetLastError()) + ").\n\nThe file may be damaged or "
                        "blocked. Download it again and copy it to the contest folder.");
        return;
    }
    auto fn = (OlbContestFn)(void*)GetProcAddress(h, "olb_contest");
    const OlbContest* m = fn ? fn() : nullptr;
    if (!m) { FreeLibrary(h); ui::error(this, file + " is not an OpenLogBook contest module."); return; }
    if (m->api > OLB_CONTEST_API) { FreeLibrary(h); ui::error(this, name + " needs a newer version of OpenLogBook."); return; }
    auto mod = std::make_unique<Module>();
    mod->host.api = OLB_CONTEST_API;
    mod->host.window = hwnd;
    mod->host.call = host_call;
    mod->file = file;
    mod->m = m;
    Module* p = mod.get();
    g_mods.push_back(std::move(mod));
    if (!m->start(&p->host)) {   // kept in memory: it may have started something
        p->m = nullptr;
        p->file.clear();
        ui::error(this, name + " could not be started.");
        return;
    }
    contest_event("theme", "name", u::get(settings, "color_scheme", "Standard"));
    m->open();
}
void App::contest_event(const Str& what, const Str& key, const Str& value) {
    Json e = Json::object();
    e["event"] = what;
    if (!key.empty()) e[key] = value;
    for (auto& x : g_mods) send(x.get(), e);
}
void App::contest_changed(const Str& db) { contest_event("log", "log", db); }
void App::initials_changed() {
    ui::set_text(fld["n3fjp_initials"], u::upper(u::trim(u::get(settings, "op_initials"))));
    contest_event("settings");
}
