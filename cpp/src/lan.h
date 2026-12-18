// Network menu: share one log between computers on the local network.
// The server is the computer that holds log.db. Clients send every log statement to it over TCP (one line of
// JSON each way), each client connection getting its own SQLite connection on the server. A client also keeps
// an "events" connection open: the server says "changed" whenever the log changes, and pings every 15 s.
// Servers answer a UDP broadcast so clients can find them. A four-digit code is asked when a computer joins.
#pragma once
#include "sqlite.h"
#include <atomic>

namespace lan {
const int PORT = 52740;        // TCP; discovery is UDP on PORT + 1

Str computer_name();
StrVec local_addresses();      // this computer's IPv4 addresses
Str random_code();             // "0000".."9999"

// ---- server
struct Peer { Str name, op, addr; int64_t since = 0; };
struct ServerHooks {
    std::function<void(const Str&)> changed;    // a log changed (any connection): "" = main log, else a contest log name; worker thread
    std::function<void(long long)> logged;      // a client logged this contact from New Contact
    std::function<void()> peers_changed;        // a computer joined or left
};
// Starts listening. "" on success, or why not.
Str server_start(const Str& log_path, int port, const Str& code, const Str& callsign, ServerHooks hooks);
void server_stop();
void server_watch(const Str& db);               // tell clients about changes to this contest log too
Str contest_path(const Str& db);                // data folder\contests\<db>.db ("" if the name is not allowed)
bool server_running();
int server_port();
void server_set_code(const Str& code);          // disconnects every client
std::vector<Peer> server_peers();

// ---- client
struct Found { Str name, call, addr, ver; int port = PORT; };
std::vector<Found> discover(int wait_ms = 1500);
// Try the address and code. "" if accepted; server_name gets the server computer's name.
Str try_server(const Str& host, int port, const Str& code, Str* server_name = nullptr);
struct ClientHooks {
    std::function<void(const Str&)> changed;    // UI thread: "" = main log, else a contest log name
    std::function<void(bool)> state;            // UI thread: true = connected, false = lost
};
// Remember where the server is and connect once (blocking, a few seconds at most); then keep the connection up.
void client_start(const Str& host, int port, const Str& code, const Str& op, ClientHooks hooks);
bool client_online();
Str client_server();                            // "NAME (192.168.1.5)"
std::shared_ptr<DbRemote> client_link(const Str& db = "");   // one more connection to the server's log (or one of its contest logs)
void client_note_logged(long long id);          // tell the server a contact was logged here (it may upload it to QRZ)

// ---- contacts logged while the server was away (data folder, pending.db)
void pending_add(const Row& q);
std::vector<std::pair<long long, Row>> pending_all();
void pending_remove(long long id);
int pending_count();
}  // namespace lan
