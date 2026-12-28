// Network menu: Off / Server / Client, the status window and the connect window (lan.cpp does the talking).
#include "app.h"
#include "lan.h"
using namespace ui;

namespace {
Str ago(int64_t since) {
    int64_t m = std::max<int64_t>(0, ((int64_t)time(nullptr) - since) / 60);
    if (m < 1) return "just now";
    if (m < 60) return std::to_string(m) + " min";
    return std::to_string(m / 60) + " h " + std::to_string(m % 60) + " min";
}

// ---------------------------------------------------------------- Network > Client...
class ConnectWindow : public Window {
public:
    explicit ConnectWindow(App* app) : app_(app) {
        create("Use the log on another computer", 620, 480, app, true, true, 520, 380);
        root.margin = S(12);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        root.add(label("Servers found on this network (click one):", f_bold), 0, 0, S(400), line_h(f_bold) + S(4), W_);
        list_.attach(this, listview(LVS_SINGLESEL));
        list_.columns({"Computer", "Callsign", "Address", "Version"}, {170, 100, 130, 80});
        list_.on_click = [this](int row) { pick(row); };
        list_.on_dblclick = [this]() { connect(); };
        root.add(list_.hwnd, 1, 0, S(500), S(160), NSEW);
        Grid* f = root.add_grid(2, 0, EW, 1, 1, {0, S(10), 0, 0});
        f->hgap = S(8);
        f->vgap = S(6);
        auto lab = [&](int r, const Str& t) { f->add(label(t, nullptr, SS_CENTERIMAGE), r, 0, text_w(t) + S(6), edit_h(), W_); };
        const Settings& s = app->settings;
        lab(0, "Server address");
        host_ = edit(u::get(s, "net_host"));
        f->add(host_, 0, 1, edit_w(18), edit_h(), W_);
        lab(1, "Port");
        port_ = edit(u::get(s, "net_port", std::to_string(lan::PORT)));
        f->add(port_, 1, 1, edit_w(7), edit_h(), W_);
        lab(2, "Four-digit code");
        code_ = edit(u::get(s, "net_client_code"), ES_NUMBER);
        SendMessageW(code_, EM_LIMITTEXT, 4, 0);
        f->add(code_, 2, 1, edit_w(6), edit_h(), W_);
        HWND hint = label("The code is shown on the server: Network > Status, code and computers.", f_small);
        color(hint, RGB(0x66, 0x66, 0x66));
        f->add(hint, 3, 1, S(420), line_h(f_small) + S(2), EW);
        status_ = label("", nullptr, SS_ENDELLIPSIS | SS_NOPREFIX);
        root.add(status_, 3, 0, S(500), line_h() + S(4), EW, 1, 1, {0, S(8), 0, 0});
        Grid* b = root.add_grid(4, 0, EW, 1, 1, {0, S(10), 0, 0});
        b->hgap = S(6);
        search_ = button("Search again", [this]() { search(); });
        b->add(search_, 0, 0, button_w("Search again"), button_h(), W_);
        b->col_weight(1, 1);
        go_ = button("Connect", [this]() { connect(); }, true);
        b->add(go_, 0, 2, button_w("Connect") + S(24), button_h() + S(4), E_);
        b->add(button("Cancel", [this]() { close(); }), 0, 3, button_w("Cancel"), button_h(), E_);
        on_enter = [this]() { connect(); };
        destroy_later();
        center_on(app);
        show();
        search();
        SetFocus(Str(text(host_)).empty() ? host_ : code_);
    }

private:
    App* app_;
    ListView list_;
    HWND host_, port_, code_, status_, search_, go_;
    std::vector<lan::Found> found_;
    bool busy_ = false;

    void pick(int row) {
        if (row < 0 || row >= (int)found_.size()) return;
        set_text(host_, found_[row].addr);
        set_text(port_, std::to_string(found_[row].port));
        SetFocus(code_);
    }
    void search() {
        if (busy_) return;
        busy_ = true;
        enable(search_, false);
        set_text(status_, "Looking for servers...");
        HWND me = hwnd;
        run_bg<std::vector<lan::Found>>([]() { return lan::discover(1500); }, [this, me](std::vector<lan::Found> f) {
            if (!IsWindow(me) || Window::from(me) != this) return;
            busy_ = false;
            enable(search_, true);
            found_ = f;
            std::vector<StrVec> rows;
            std::vector<long long> ids;
            for (size_t i = 0; i < f.size(); i++) {
                rows.push_back({f[i].name, f[i].call, f[i].addr + (f[i].port == lan::PORT ? "" : ":" + std::to_string(f[i].port)), f[i].ver});
                ids.push_back((long long)i);
            }
            list_.set_rows(rows, ids);
            set_text(status_, f.empty() ? "No server answered. Type its address instead (Network > Status on the server shows it)."
                                        : std::to_string(f.size()) + (f.size() == 1 ? " server found." : " servers found."));
            if (f.size() == 1 && Str(text(host_)).empty()) pick(0);
        });
    }
    void connect() {
        if (busy_) return;
        Str host = u::trim(text(host_)), code = u::trim(text(code_));
        int port = (int)u::to_int(u::trim(text(port_))).value_or(0);
        if (host.empty()) { warn(this, "Pick a server, or type its address."); return; }
        if (port <= 0 || port > 65535) { warn(this, "The port is a number, normally " + std::to_string(lan::PORT) + "."); return; }
        if (code.size() != 4 || !u::is_digits(code)) { warn(this, "Enter the four-digit code shown on the server."); SetFocus(code_); return; }
        busy_ = true;
        enable(go_, false);
        set_text(status_, "Connecting to " + host + "...");
        HWND me = hwnd;
        using R = std::pair<Str, Str>;
        run_bg<R>([host, port, code]() { Str name; Str e = lan::try_server(host, port, code, &name); return R{e, name}; },
                  [this, me, host, port, code](R r) {
                      if (!IsWindow(me) || Window::from(me) != this) return;
                      busy_ = false;
                      enable(go_, true);
                      if (!r.first.empty()) { set_text(status_, ""); warn(this, "Could not connect: " + r.first + "."); return; }
                      set_text(status_, "Connected to " + r.second + ".");
                      if (!ask(this, "The code was accepted by " + r.second + ".\n\nOpenLogBook will restart and use the log on " +
                                         r.second + ". This computer's own log stays as it is and is used again when you choose "
                                         "Network > Off.\n\nRestart now?"))
                          return;
                      Settings v = {{"net_mode", "client"}, {"net_host", host}, {"net_port", std::to_string(port)},
                                    {"net_client_code", code}, {"net_server_name", r.second}};
                      for (auto& [k, x] : v) app_->settings[k] = x;
                      app_->log->set_settings(v);
                      close();
                      app_->restart_app();
                  });
    }
};

// ---------------------------------------------------------------- Network > Status, code and computers
class NetWindow : public Window {
public:
    explicit NetWindow(App* app) : app_(app) {
        create("Network", 640, 460, app, true, false, 520, 360);
        root.margin = S(12);
        root.col_weight(0, 1);
        root.row_weight(4, 1);
        mode_ = label("", f_bold, SS_NOPREFIX);
        root.add(mode_, 0, 0, S(560), line_h(f_bold) + S(4), EW);
        info_ = label("", nullptr, SS_NOPREFIX);
        root.add(info_, 1, 0, S(560), line_h() * 3 + S(4), EW, 1, 1, {0, S(4), 0, 0});
        Grid* c = root.add_grid(2, 0, W_, 1, 1, {0, S(6), 0, S(6)});
        c->hgap = S(8);
        code_lbl_ = label("Code", nullptr, SS_CENTERIMAGE);
        c->add(code_lbl_, 0, 0, text_w("Code") + S(4), edit_h() + S(8), W_);
        code_ = label("", f_mono_big, SS_CENTERIMAGE);
        c->add(code_, 0, 1, text_w("8888", f_mono_big) + S(12), edit_h() + S(8), W_);
        newc_ = button("New code", [this]() { set_code(lan::random_code()); });
        c->add(newc_, 0, 2, button_w("New code"), button_h(), W_);
        own_ = edit("", ES_NUMBER);
        SendMessageW(own_, EM_LIMITTEXT, 4, 0);
        SendMessageW(own_, EM_SETCUEBANNER, FALSE, (LPARAM)L"own");
        c->add(own_, 0, 3, edit_w(5), edit_h(), W_, 1, 1, {S(16), 0, 0, 0});
        usec_ = button("Use this code", [this]() {
            Str v = u::trim(text(own_));
            if (v.size() != 4 || !u::is_digits(v)) { warn(this, "A code is four digits."); return; }
            set_code(v);
            set_text(own_, "");
        });
        c->add(usec_, 0, 4, button_w("Use this code"), button_h(), W_);
        peers_lbl_ = label("Computers using this log:", nullptr);
        root.add(peers_lbl_, 3, 0, S(400), line_h() + S(2), W_);
        list_.attach(this, listview(LVS_SINGLESEL));
        list_.columns({"Computer", "Operator", "Address", "Connected for"}, {170, 80, 130, 120});
        root.add(list_.hwnd, 4, 0, S(560), S(150), NSEW);
        Grid* b = root.add_grid(5, 0, EW, 1, 1, {0, S(10), 0, 0});
        b->hgap = S(6);
        a1_ = button("Be the server", [this]() { app_->set_net_mode(app_->net_mode() == "off" ? "server" : "off"); fill(); });
        b->add(a1_, 0, 0, button_w("Stop using the server's log"), button_h(), W_);
        a2_ = button("Connect to a server...", [this]() { app_->set_net_mode("client"); });
        b->add(a2_, 0, 1, button_w("Connect to a server..."), button_h(), W_);
        b->col_weight(2, 1);
        b->add(button("Close", [this]() { close(); }), 0, 3, button_w("Close"), button_h(), E_);
        destroy_later();
        set_timer(2000, [this]() { fill(); });
        fill();
        center_on(app);
        show();
    }
    void fill() {
        Str m = app_->net_mode();
        bool srv = m == "server", cli = m == "client";
        for (HWND h : {code_lbl_, code_, newc_, own_, usec_, peers_lbl_, list_.hwnd}) ShowWindow(h, srv ? SW_SHOW : SW_HIDE);
        if (srv) {
            set_text(mode_, "This computer is the server: other computers can use its log.");
            Str addr = u::join(lan::local_addresses(), ", ");
            set_text(info_, "Address: " + (addr.empty() ? Str("(none found)") : addr) + "    Port: " + std::to_string(lan::server_port()) +
                                "\nOn the other computer choose Network > Client and enter this code. The first time, Windows may "
                                "ask whether OpenLogBook may use the network: allow it on private networks.");
            set_text(code_, u::get(app_->settings, "net_code"));
            auto peers = lan::server_peers();
            std::vector<StrVec> rows;
            std::vector<long long> ids;
            for (size_t i = 0; i < peers.size(); i++) {
                rows.push_back({peers[i].name, peers[i].op, peers[i].addr, ago(peers[i].since)});
                ids.push_back((long long)i);
            }
            list_.set_rows(rows, ids);
            set_text(peers_lbl_, peers.empty() ? Str("No other computer is using this log yet.")
                                               : "Computers using this log: " + std::to_string(peers.size()));
            set_text(a1_, "Stop being the server");
        } else if (cli) {
            bool on = lan::client_online();
            int waiting = lan::pending_count();
            set_text(mode_, "This computer uses the log on " + lan::client_server() + ".");
            set_text(info_, Str(on ? "Connected." : "The server cannot be reached right now. Trying again every few seconds.") +
                                (waiting ? "\n" + std::to_string(waiting) + " contact(s) logged here are waiting to be sent to the server."
                                         : Str("")) +
                                "\nQRZ uploads and backups are done by the server computer.");
            set_text(a1_, "Stop using the server's log");
        } else {
            set_text(mode_, "This computer uses its own log.");
            set_text(info_, "Be the server to let other computers on this network use this log, or connect to another "
                            "computer's log.");
            set_text(a1_, "Be the server");
        }
        set_text(a2_, cli ? "Connect to another server..." : "Connect to a server...");
        relayout();
    }

private:
    App* app_;
    ListView list_;
    HWND mode_, info_, code_lbl_, code_, newc_, own_, usec_, peers_lbl_, a1_, a2_;
    void set_code(const Str& c) {
        if (!lan::server_peers().empty() &&
            !ask(this, "Every computer using this log is disconnected and needs the new code. Change the code?"))
            return;
        app_->settings["net_code"] = c;
        app_->log->set_settings({{"net_code", c}});
        lan::server_set_code(c);
        fill();
    }
};
NetWindow* g_net = nullptr;
}  // namespace

// ---------------------------------------------------------------- App
Str App::net_mode() {
    if (log->remote()) return "client";
    return lan::server_running() ? "server" : "off";
}
void App::open_network_window() {
    if (g_net && g_net->hwnd) { SetForegroundWindow(g_net->hwnd); g_net->fill(); return; }
    g_net = new NetWindow(this);
    g_net->on_destroy = []() { g_net = nullptr; };
}
void App::update_net_ui() {
    Str m = net_mode();
    check_net_menu(m);
    Str t;
    if (m == "server") {
        size_t n = lan::server_peers().size();
        t = "Server: " + (n ? std::to_string(n) + (n == 1 ? " computer" : " computers") : Str("no clients"));
        uncolor(net_lbl_);
    } else if (m == "client") {
        int waiting = lan::pending_count();
        if (lan::client_online()) { t = "Client of " + u::get(settings, "net_server_name", "server"); uncolor(net_lbl_); }
        else {
            t = "Server not reachable" + (waiting ? " - " + std::to_string(waiting) + " waiting" : Str());
            color(net_lbl_, RGB(0xFF, 0xFF, 0xFF), RGB(0xC0, 0x30, 0x30));
        }
    }
    set_text(net_lbl_, t);
    ShowWindow(net_lbl_, t.empty() ? SW_HIDE : SW_SHOW);
    if (g_net && g_net->hwnd) g_net->fill();
}
void App::start_server(bool quiet) {
    Str code = u::get(settings, "net_code");
    if (code.size() != 4 || !u::is_digits(code)) {
        code = lan::random_code();
        settings["net_code"] = code;
        log->set_settings({{"net_code", code}});
    }
    lan::ServerHooks h;
    h.changed = [this](const Str& db) { ui::post([this, db]() { if (db.empty()) log_changed_elsewhere(); else contest_changed(db); }); };
    h.logged = [this](long long id) {
        ui::post([this, id]() {   // a client logged it in New Contact: upload as if logged here
            if (ui::checked(qrz_live_) && !u::get(settings, "qrz_logbook_key").empty()) upload_one(id);
        });
    };
    h.peers_changed = [this]() { ui::post([this]() { update_net_ui(); }); };
    int port = (int)u::to_int(u::get(settings, "net_port", std::to_string(lan::PORT))).value_or(lan::PORT);
    Str e = lan::server_start(log->path, port, code, u::upper(u::get(settings, "station_callsign")), h);
    if (!e.empty()) {
        if (!quiet) ui::warn(this, "This computer could not become the server: " + e + ".");
        else status("Network server not started: " + e);
        update_net_ui();
        return;
    }
    settings["net_mode"] = "server";
    log->set_settings({{"net_mode", "server"}});
    update_net_ui();
}
void App::set_net_mode(const Str& want) {
    Str now = net_mode();
    if (want == "client") { new ConnectWindow(this); return; }
    if (now == want) { if (want != "off") open_network_window(); update_net_ui(); return; }
    if (now == "client") {
        int waiting = lan::pending_count();
        Str msg = "Stop using the log on " + lan::client_server() + " and go back to this computer's own log?" +
                  (waiting ? "\n\n" + std::to_string(waiting) + " contact(s) logged while the server was away have not "
                             "been sent yet. They stay on this computer and are sent the next time it connects." : Str()) +
                  "\n\nOpenLogBook restarts.";
        if (!ui::ask(this, msg)) { update_net_ui(); return; }
        Settings v = {{"net_mode", want}};
        for (auto& [k, x] : v) settings[k] = x;
        log->set_settings(v);
        restart_app();
        return;
    }
    if (want == "server") { start_server(false); if (net_mode() == "server") open_network_window(); return; }
    lan::server_stop();
    want_off();
}
void App::want_off() {
    settings["net_mode"] = "off";
    log->set_settings({{"net_mode", "off"}});
    update_net_ui();
}
// Another computer (or a client of this server) changed the log: show it, without refreshing over and over.
void App::log_changed_elsewhere() {
    if (net_timer_) return;
    net_timer_ = after(400, [this]() { net_timer_ = 0; refresh_log(); });
}
void App::net_state(bool online) {
    if (online) {
        auto waiting = lan::pending_all();
        int sent = 0;
        for (auto& [pid, q] : waiting) {
            long long id = log->add_qso(q);
            if (id <= 0) break;   // gone again
            lan::client_note_logged(id);
            lan::pending_remove(pid);
            sent++;
        }
        status("Connected to " + lan::client_server() + (sent ? " - sent " + std::to_string(sent) + " contact(s) logged while it was away" : Str()));
        refresh_log();
    } else {
        status("The server cannot be reached. New contacts are kept on this computer until it is back.");
        refresh_log();
    }
    update_net_ui();
}
void App::restart_app() {
    restart_ = true;
    on_exit();
    if (hwnd) { restart_ = false; return; }   // exit was cancelled
}
void App::spawn_again() {
    lan::server_stop();
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    SetEnvironmentVariableW(L"HAMLOG_OPEN_LOG", open_next_.empty() ? nullptr : u::W(open_next_).c_str());
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
    if (CreateProcessW(exe, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
}
