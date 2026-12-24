// Free offline data: FCC ULS (USA), ISED Canada, country-files.com cty.csv; prefix -> country resolver.
#pragma once
#include "database.h"
#include "bands.h"
#include <atomic>

// Where each download comes from. Settings > Download addresses can change any of them (setting "url_<key>");
// an empty setting means the built-in address.
struct DownloadSource { Str key, title, def, about; };
const std::vector<DownloadSource>& download_sources();
Str download_url(const Str& key);              // the address to use now
void set_download_urls(const Settings& s);     // called at start and when Settings are saved

struct Cancelled : std::runtime_error { Cancelled() : std::runtime_error("Cancelled") {} };

using StatusFn = std::function<void(const Str&)>;
using ProgressFn = std::function<void(int64_t, int64_t)>;

void download(const Str& url, const Str& dest, ProgressFn progress = nullptr, std::atomic<bool>* cancel = nullptr);
long long update_fcc(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr,
                     std::atomic<bool>* cancel = nullptr, const Str& zip_path = "");
long long update_ised(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr,
                      std::atomic<bool>* cancel = nullptr, const Str& zip_path = "");
long long update_cty(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr,
                     std::atomic<bool>* cancel = nullptr, const Str& path = "");
Str downloads_dir();

struct CtyEntity { Str prefix, name, dxcc, cont, cqz, ituz; double lat = 0, lon = 0, gmt = 0; };
struct CtyPrefix { Str prefix; int exact = 0; Str entity, cqz, ituz, cont; };
void parse_cty_csv(const Str& text, std::vector<CtyEntity>& ents, std::vector<CtyPrefix>& pfx);

struct CountryHit { Str country, dxcc, cont, cqz, ituz, prefix; double lat = 0, lon = 0, gmt = 0; };

class CountryResolver {
public:
    explicit CountryResolver(CallbookDB& cb) : cb_(cb) { reload(); }
    void reload();
    bool loaded() const { return !entities_.empty(); }
    std::optional<CountryHit> resolve(const Str& call) const;
private:
    std::optional<CountryHit> result(const CtyPrefix& hit) const;
    const CtyPrefix* longest(const Str& s) const;
    CallbookDB& cb_;
    std::map<Str, CtyEntity> entities_;
    std::map<Str, CtyPrefix> prefix_, exact_;
    size_t max_len_ = 0;
};

// POTA park: grid square and name from api.pota.app, remembered in callbook.db. Blocks: call from a worker thread.
struct ParkInfo { bool ok = false; Str ref, grid, name, error; int regions = 1; };   // regions: states/provinces it lies in
ParkInfo pota_park(CallbookDB& cb, const Str& ref);
// Name of a SOTA summit or WWFF area ("SOTA|W4V/SH-002", "WWFF|KFF-0001") from Spothole's reference lookup.
ParkInfo named_place(CallbookDB& cb, const Str& key);
Str first_pota_park(const Str& field);   // "us-1234, US-5678" -> "US-1234"; old K-/VE- numbers -> US-/CA-; "" if none
// Download POTA's list of all parks; refresh_ does so only if the copy in callbook.db is over 30 days old. Both throw on failure.
long long update_pota_parks(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr, std::atomic<bool>* cancel = nullptr);
void refresh_pota_parks(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr, std::atomic<bool>* cancel = nullptr);
std::map<Str, ParkInfo> all_pota_parks(CallbookDB& cb);

// The areas of World Wide Flora and Fauna, from the directory on wwff.co (over 30 days old: downloaded again). Active ones only.
struct WwffArea { Str ref, name, from, to; double lat = 0, lon = 0; };   // from, to: YYYYMMDD or ""
void refresh_wwff(CallbookDB& cb, StatusFn status = nullptr, ProgressFn progress = nullptr, std::atomic<bool>* cancel = nullptr);
std::vector<WwffArea> all_wwff(CallbookDB& cb);

// Data > Update ALL offline data automatically. every: never, daily, weekly, 2weeks, monthly; day: 0 = Monday ... 6 = Sunday
// (weekly and 2weeks). A list last updated before this moment is due: UTC "YYYY-MM-DD HH:MM", as callbook.db keeps its dates;
// "" = never. ymd is the local date: {year, month, day}.
struct DataSchedule { Str every = "weekly"; int day = 0; };
DataSchedule data_schedule(const Settings& s);
Str data_due_before(const DataSchedule& d, int year, int month, int day);
