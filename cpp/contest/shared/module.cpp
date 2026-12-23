#include "module.h"
#include "sectmap.h"

namespace {
const OlbHost* H = nullptr;
ContestModule mod;
int next_id = 1;
std::map<int, std::function<void(const Json&)>> waiting;   // for replies

HINSTANCE this_dll() {
    HMODULE h = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)(void*)&this_dll, &h);
    return h;
}
Str ask_host(const Str& op, const Json& args) {
    Str out;
    int rc = H->call(H, op.c_str(), args.dump().c_str(), [](void* c, const char* p, size_t n) { ((Str*)c)->assign(p, n); }, &out);
    if (rc == OLB_OFFLINE) throw host::Offline(out);
    if (rc != OLB_OK) throw host::Error(out);
    return out;
}
Json ask(const Str& op, std::initializer_list<std::pair<const char*, Json>> args = {}) {
    Json a = Json::object();
    for (auto& [k, v] : args) a[k] = v;
    return Json::parse(ask_host(op, a));
}
Json to_json(const Row& q) {
    Json j = Json::object();
    for (auto& [k, v] : q) j[k] = v;
    return j;
}
Json to_json(const std::vector<Row>& v) {
    Json j = Json::array();
    for (auto& q : v) j.push(to_json(q));
    return j;
}
Row to_row(const Json& j) {
    Row q;
    for (auto& [k, v] : j.o) q[k] = v.str();
    return q;
}
std::vector<Row> to_rows(const Json& j) {
    std::vector<Row> v;
    for (auto& x : j.a) v.push_back(to_row(x));
    return v;
}
int wait_for(std::function<void(const Json&)> fn) { waiting[next_id] = std::move(fn); return next_id++; }
void load_settings() { host::settings = to_row(ask("settings", {{"prefix", mod.prefix}})); }

// ---------------------------------------------------------------- called by OpenLogBook: nothing may be thrown out
int start(const OlbHost* h) {
    try {
        H = h;
        ui::init(this_dll());
        mod = contest_module();
        load_settings();
        return 1;
    } catch (...) { return 0; }
}
void open() {
    try { mod.open(); } catch (std::exception& e) { ui::error(nullptr, e.what()); } catch (...) {}
}
int translate(MSG* m) {
    try {
        HWND root = m->hwnd ? GetAncestor(m->hwnd, GA_ROOT) : nullptr;
        return root && ui::Window::from(root) && ui::translate(*m) ? 1 : 0;
    } catch (std::exception& e) { ui::error(nullptr, e.what()); return 1; } catch (...) { return 1; }
}
void event(const char* json) {
    try {
        Json e = Json::parse(json);
        Str what = e["event"].str();
        if (what == "settings") { load_settings(); if (mod.settings_changed) mod.settings_changed(); }
        else if (what == "theme") ui::set_theme(e["name"].str());
        else if (what == "log") { if (mod.log_changed) mod.log_changed(e["log"].str()); }
        else if (what == "reply") {
            auto it = waiting.find((int)u::to_int(e["id"].str()).value_or(0));
            if (it == waiting.end()) return;
            auto fn = std::move(it->second);
            waiting.erase(it);
            fn(e);
        }
    } catch (std::exception& e) { ui::error(nullptr, e.what()); } catch (...) {}
}
const OlbContest CONTEST = {1, start, open, translate, event};
}  // namespace

extern "C" __declspec(dllexport) const OlbContest* olb_contest(void) { return &CONTEST; }
extern "C" __declspec(dllexport) void olb_dates(int year, OlbOut out, void* ctx) {
    Str text = "[]";
    try {
        if (!mod.open) mod = contest_module();
        Json v = Json::array();
        if (mod.dates) for (auto& w : mod.dates(year)) {
            Json j = Json::object();
            j["name"] = w.name; j["start"] = (long long)w.start; j["end"] = (long long)w.end; j["due"] = w.due;
            v.push(j);
        }
        text = v.dump();
    } catch (...) {}
    out(ctx, text.data(), text.size());
}

namespace host {
Settings settings;
void save(const Settings& v) { ask("set_settings", {{"prefix", mod.prefix}, {"values", to_json(v)}}); }   // a "settings" event follows
Str program() { Json j = ask("app"); return j["name"].str() + " " + j["version"].str(); }
Str version() {
    HRSRC r = FindResourceW(this_dll(), L"MODULE_VERSION", MAKEINTRESOURCEW(10));
    HGLOBAL g = r ? LoadResource(this_dll(), r) : nullptr;
    return g ? u::trim(Str((const char*)LockResource(g), SizeofResource(this_dll(), r)).c_str()) : Str();
}
HWND window() { return H->window; }
Str form(const Str& key) { return ask("form", {{"key", key}})["value"].str(); }
void status(const Str& text) { ask("status", {{"text", text}}); }
std::vector<Row> previous(const Str& call) { return to_rows(ask("previous", {{"call", call}})); }
Row country(const Str& call) {
    static std::map<Str, Row> seen;
    auto it = seen.find(call);
    if (it != seen.end()) return it->second;
    Row q;
    try { q = to_row(ask("country", {{"call", call}})); } catch (Error&) {}   // OpenLogBook before 1.67.0 cannot tell
    return seen[call] = q;
}
void lookup(const Str& call, std::function<void(const Row&)> done) {
    ask("lookup", {{"call", call}, {"id", wait_for([done](const Json& e) { done(to_row(e["row"])); })}});
}
void map(const std::vector<Row>& rows, const Str& title) { ask("map", {{"title", title}, {"rows", to_json(rows)}}); }
void export_adif(const std::vector<Row>& rows, const Str& path) { ask("export_adif", {{"path", path}, {"rows", to_json(rows)}}); }
void copy_main(const std::vector<Row>& rows, std::function<void(int, int)> done) {
    ask("copy_main", {{"rows", to_json(rows)}, {"id", wait_for([done](const Json& e) {
        if (e.has("error")) ui::error(nullptr, e["error"].str());
        else done((int)e["added"].num(), (int)e["dupes"].num());
    })}});
}
bool server_lost() { Json j = ask("net"); return j["remote"].b && !j["online"].b; }

Log::Log(const Str& name) : name_(name) { ask("log_open", {{"log", name}}); }
Log::~Log() { try { ask("log_close", {{"log", name_}}); } catch (...) {} }
std::vector<Row> Log::rows() { return to_rows(ask("log_rows", {{"log", name_}})); }
std::optional<Row> Log::get(long long id) {
    Json j = ask("log_get", {{"log", name_}, {"id", id}});
    if (j.t != Json::Object) return std::nullopt;
    return to_row(j);
}
void Log::add(const Row& q) { ask("log_add", {{"log", name_}, {"row", to_json(q)}}); }
void Log::update(long long id, const Row& q, const Str& label) {
    ask("log_update", {{"log", name_}, {"id", id}, {"row", to_json(q)}, {"label", label}});
}
void Log::remove(const std::vector<long long>& ids, const Str& label) {
    Json v = Json::array();
    for (long long i : ids) v.push(i);
    ask("log_delete", {{"log", name_}, {"ids", v}, {"label", label}});
}
Str Log::undo() { return ask("log_undo", {{"log", name_}})["label"].str(); }
Str Log::undo_label() { return ask("log_undo_label", {{"log", name_}})["label"].str(); }
}  // namespace host

// for sectmap.cpp: the outlines are in OpenLogBook's world map
std::vector<std::vector<std::pair<float, float>>> map_feature_rings(const Str& name) {
    std::vector<std::vector<std::pair<float, float>>> v;
    Json a = Json::object();
    a["name"] = name;
    for (auto& ring : u::split(ask_host("outline", a), ';', true)) {
        StrVec n = u::split(ring, ' ', true);
        v.emplace_back();
        for (size_t i = 0; i + 1 < n.size(); i += 2) v.back().push_back({strtof(n[i].c_str(), nullptr), strtof(n[i + 1].c_str(), nullptr)});
    }
    return v;
}
