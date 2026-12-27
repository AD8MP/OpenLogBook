// QRZ.com XML callsign lookup and QRZ Logbook API (upload / download). Combined callsign lookup.
#pragma once
#include "adif.h"
#include "datasources.h"
#include <mutex>
#include <memory>

struct QRZError : std::runtime_error { using std::runtime_error::runtime_error; };

class QRZLookup {
public:
    QRZLookup(const Str& user, const Str& pass) : user_(user), pass_(pass) {}
    Row login();                                  // session info
    std::optional<Row> lookup(const Str& call);   // QSO-style fields, or nullopt if not found
    Row info;
private:
    Str user_, pass_, key_;
    std::mutex lock_;
};

Str qrz_adif(const Row& qso);   // the contact as it is sent to the QRZ Logbook: without Notes (private)
class QRZLogbook {
public:
    explicit QRZLogbook(const Str& api_key) : key_(u::trim(api_key)) {}
    std::map<Str, Str> status();
    // status: OK / DUPE / FAIL; second = logid or reason
    std::pair<Str, Str> upload(const Row& qso, bool replace = false);
    std::vector<Row> fetch_all(std::function<void(int)> progress = nullptr, int page = 250);
private:
    std::map<Str, Str> call(std::vector<std::pair<Str, Str>> data);
    Str key_;
};

// HamQTH.com XML lookup: free, needs a (free) HamQTH account. Sessions last an hour.
class HamQTHLookup {
public:
    HamQTHLookup(const Str& user, const Str& pass) : user_(user), pass_(pass) {}
    void login();
    std::optional<Row> lookup(const Str& call);   // QSO-style fields, or nullopt if not found
private:
    Str user_, pass_, sid_;
    double sid_time_ = 0;
    std::mutex lock_;
};

// The lookup methods, in the order they are tried (Tools > Lookup methods). Setting "lookup_methods":
// "qrz=1,hamqth=0,callbook=1,log=1,cty=1". Older settings (qrz_enabled, lookup_order) give the first list.
struct LookupMethod { Str key; bool on = true; };
std::vector<LookupMethod> lookup_methods(const std::map<Str, Str>& settings);
Str lookup_methods_text(const std::vector<LookupMethod>& v);
Str lookup_method_title(const Str& key);
bool lookup_on(const std::map<Str, Str>& settings, const Str& key);

// Callsign lookup: each method in turn fills in only what the ones before it left empty. Of QRZ, HamQTH and the
// offline callbook only the first that knows the station is asked. Result values are text;
// lat/lon/dist_km/sp_bearing/lp_bearing/lp_km/my_lat/my_lon are decimal numbers.
using LogLookupFn = std::function<std::optional<Row>(const Str& call)>;   // the newest details in your own log
class Lookup {
public:
    Lookup(CallbookDB& cb, CountryResolver* res, std::shared_ptr<QRZLookup> qrz, std::shared_ptr<HamQTHLookup> hq, const std::map<Str, Str>& settings,
           LogLookupFn from_log = nullptr)
        : cb_(cb), resolver_(res), qrz_(qrz), hamqth_(hq), methods_(lookup_methods(settings)), from_log_(std::move(from_log)) {}
    std::optional<Row> offline(const Str& call);
    Row lookup(const Str& call, const Str& my_grid, StrVec& errors);
private:
    CallbookDB& cb_;
    CountryResolver* resolver_;
    std::shared_ptr<QRZLookup> qrz_;   // shared: a lookup still running keeps them
    std::shared_ptr<HamQTHLookup> hamqth_;
    std::vector<LookupMethod> methods_;
    LogLookupFn from_log_;
};
void add_path(Row& res, const Str& my_grid);
Str num_text(double v, int decimals = 6);
bool region_centroid(const Str& state, double& lat, double& lon);   // US state / CA province centre
