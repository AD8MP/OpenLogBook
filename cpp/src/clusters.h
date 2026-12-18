// DX clusters: the user's list of nodes (Settings > Spotting), the telnet connections to the ones turned on, and
// posting a spot through one of them.
#pragma once
#include "spots.h"
#include "database.h"

struct ClusterNode {
    Str name, host;
    int port = 7300;
    Str software;          // DXSpider, CC Cluster, AR-Cluster, Other: only decides the wording of the skimmer command
    Str call;              // log in as ("" = the callsign spots are sent under), e.g. AD8MP-1 for a second connection
    Str password;          // only for nodes that ask
    Str commands;          // sent after logging in, separated by ;
    Str notes;
    bool on = false;       // stay connected while DX spots are shown
    bool skimmer = false;  // show automatic (skimmer / RBN) spots
};
std::vector<ClusterNode> starter_clusters();
std::vector<ClusterNode> load_clusters(const Settings& s);   // the saved list; the starting list if none was saved yet
Str dump_clusters(const std::vector<ClusterNode>& v);        // for the dx_clusters setting
Str cluster_login(const ClusterNode& n, const Settings& s);  // callsign to log in with, "" if none is set

// The connections run while a spot list is on screen.
void clusters_run(bool on, const Settings& s);
void clusters_apply(const Settings& s);                      // after the settings changed
bool clusters_running();
std::map<Str, Str> clusters_state();                         // name -> "Connected - 12 spots", "Cannot connect ...", ...
void clusters_count(int& connected, int& on);
std::vector<Spot> clusters_new(uint64_t& since);             // spots that came in after `since`, which moves on

bool parse_cluster_line(const Str& line, Spot& out, bool& skimmer);   // a "DX de" line or one from sh/dx
// Both block: call from a worker thread. "" = success.
Str cluster_post(const ClusterNode& n, const Str& login, const Str& khz, const Str& call, const Str& text);
Str cluster_test(const ClusterNode& n, const Str& login);
