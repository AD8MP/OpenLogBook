#include "adif.h"
#include "bands.h"
#include <regex>
#include <algorithm>

const char* MAP_IGNORE = "";
const char* MAP_NOTES = "@notes";
const char* MAP_COMMENT = "@comment";
const std::set<Str> COPYABLE = {"event", "light", "other", "other0", "other1", "other2", "other3", "other4",
                                "other5", "other6", "other7", "other8", "other9"};
const std::set<Str> REF_COLUMNS = {"pota_ref", "my_pota_ref", "sota_ref", "my_sota_ref", "wwff_ref", "my_wwff_ref", "iota"};

static const std::map<Str, Str> NON_ADIF = {{"qrz_logid", "APP_QRZLOG_LOGID"}};
static const std::map<Str, Str> IMPORT_ALIASES = {
    {"APP_QRZLOG_LOGID", "qrz_logid"}, {"APP_HAMLOG_NOTES", "notes"}, {"NOTES_INTL", "notes"},
    {"COMMENT_INTL", "comment"}, {"NAME_INTL", "name"}, {"QTH_INTL", "qth"}, {"ADDRESS_INTL", "address"}};

size_t utf8_len(const Str& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}
// byte offset after advancing `count` code points from `pos`
static size_t utf8_advance(const Str& s, size_t pos, size_t count) {
    while (pos < s.size() && count > 0) {
        pos++;
        while (pos < s.size() && ((unsigned char)s[pos] & 0xC0) == 0x80) pos++;
        count--;
    }
    return pos;
}
static bool is_name_ch(char c) { return isalnum((unsigned char)c) || c == '_'; }

// Try to match <NAME[:LEN[:T]]> at s[i]=='<'. On success fills name/len/end.
static bool match_tag(const Str& s, size_t i, Str& name, long& len, size_t& end) {
    size_t j = i + 1;
    while (j < s.size() && is_name_ch(s[j])) j++;
    if (j == i + 1) return false;
    name = u::upper(s.substr(i + 1, j - i - 1));
    len = 0;
    if (j < s.size() && s[j] == ':') {
        size_t k = j + 1;
        while (k < s.size() && isdigit((unsigned char)s[k])) k++;
        if (k == j + 1) {
            // "<NAME:T>" (type without length) is not matched by the Python regex either
            return false;
        }
        len = std::stol(s.substr(j + 1, std::min<size_t>(k - j - 1, 9)));
        j = k;
        if (j < s.size() && s[j] == ':') {
            if (j + 1 < s.size() && isalpha((unsigned char)s[j + 1])) j += 2;
            else return false;
        }
    }
    if (j >= s.size() || s[j] != '>') return false;
    end = j + 1;
    return true;
}

std::vector<AdifRecord> parse_adif(const Str& text) {
    std::vector<AdifRecord> records;
    size_t pos = 0;
    Str low = u::lower(text);
    size_t eoh = low.find("<eoh>");
    if (eoh != Str::npos) pos = eoh + 5;
    else {
        Str t = u::trim(text);
        if (t.empty() || t[0] != '<') { size_t f = text.find('<'); pos = f == Str::npos ? 0 : f; }
    }
    AdifRecord cur;
    while (pos < text.size()) {
        size_t lt = text.find('<', pos);
        if (lt == Str::npos) break;
        Str name; long len; size_t end;
        if (!match_tag(text, lt, name, len, end)) { pos = lt + 1; continue; }
        if (name == "EOR") { if (!cur.empty()) records.push_back(cur); cur.clear(); pos = end; continue; }
        if (name == "EOH") { cur.clear(); pos = end; continue; }
        size_t vend = utf8_advance(text, end, (size_t)std::max(0L, len));
        cur[name] = text.substr(end, vend - end);
        pos = vend;
    }
    return records;
}

Row record_to_qso(const AdifRecord& rec) {
    Row q;
    for (auto& kv : rec) {
        Str v = u::trim(kv.second);
        if (v.empty()) continue;
        auto al = IMPORT_ALIASES.find(kv.first);
        if (al != IMPORT_ALIASES.end()) {
            if (u::get(q, al->second).empty()) q[al->second] = v;
            continue;
        }
        Str col = u::lower(kv.first);
        if (is_qso_column(col) || col == "sig" || col == "sig_info" || col == "my_sig" || col == "my_sig_info") q[col] = v;
    }
    for (const char* f : {"lat", "lon"})
        if (q.count(f)) q[f] = parse_adif_latlon(q[f]);
    for (const char* f : {"time_on", "time_off"})
        if (q.count(f) && q[f].size() == 4) q[f] += "00";
    if (u::get(q, "band").empty() && !u::get(q, "freq").empty()) {
        Str b = freq_to_band(q["freq"]);
        if (!b.empty()) q["band"] = b;
    }
    if (!u::get(q, "band").empty()) q["band"] = u::lower(q["band"]);
    for (const char* f : {"mode", "submode", "call"})
        if (!u::get(q, f).empty()) q[f] = u::upper(q[f]);
    // POTA / WWFF loggers often only use the generic SIG fields; here a park has one field, and SIG is written on export
    const char* sets[2][4] = {{"sig", "sig_info", "pota_ref", "wwff_ref"}, {"my_sig", "my_sig_info", "my_pota_ref", "my_wwff_ref"}};
    for (auto& s : sets) {
        Str kind = u::upper(u::get(q, s[0]));
        Str info = u::get(q, s[1]);
        if (!info.empty()) {
            if (kind == "POTA" && u::get(q, s[2]).empty()) q[s[2]] = u::upper(info);
            else if (kind == "WWFF" && u::get(q, s[3]).empty()) q[s[3]] = u::upper(info);
        }
        q.erase(s[0]);
        q.erase(s[1]);
    }
    return q;
}

static Str field(const Str& name, const Str& value) {
    return "<" + name + ":" + std::to_string(utf8_len(value)) + ">" + value + " ";
}

Str qso_to_adif(const Row& q, bool standard_only) {
    Str out;
    for (auto& c : QSO_COLUMNS()) {
        if (standard_only && NONSTANDARD_COLUMNS().count(c)) continue;
        Str v = u::trim(u::get(q, c));
        if (v.empty()) continue;
        if (c == "lat" || c == "lon") {
            v = adif_latlon(v, c == "lat");
            if (v.empty()) continue;
        }
        if (c == "qrzcom_qso_upload_status" && v != "Y" && v != "N" && v != "M") continue;
        auto na = NON_ADIF.find(c);
        Str name = na != NON_ADIF.end() ? na->second : u::upper(c);
        v = u::replace_all(v, "\r\n", "\n");
        out += field(name, v);
    }
    // SIG / SIG_INFO, theirs and mine: what Parks on the Air reads. One park, the first, without its @location.
    const char* sets[2][5] = {{"sig", "sig_info", "pota_ref", "wwff_ref", ""}, {"my_sig", "my_sig_info", "my_pota_ref", "my_wwff_ref", "MY_"}};
    for (auto& s : sets) {
        Str kind, info;
        auto first = [](const Str& refs) { Str r = u::upper(u::trim(refs)); return r.substr(0, r.find_first_of(", \t\r\n@")); };
        if (info = first(u::get(q, s[2])); !info.empty()) kind = "POTA";
        else if (info = first(u::get(q, s[3])); !info.empty()) kind = "WWFF";
        else { kind = u::trim(u::get(q, s[0])); info = u::trim(u::get(q, s[1])); }   // a log that still holds another program's
        if (kind.empty() || info.empty()) continue;
        out += field(Str(s[4]) + "SIG", kind) + field(Str(s[4]) + "SIG_INFO", info);
    }
    return out + "<EOR>\n";
}

Str adif_header() {
    Str ts = u::utc_str("%Y%m%d %H%M%S");
    return Str(APP_NAME) + " ADIF export\n" + field("ADIF_VER", "3.1.4") + "\n" + field("CREATED_TIMESTAMP", ts) + "\n" +
           field("PROGRAMID", APP_NAME) + "\n" + field("PROGRAMVERSION", APP_VERSION) + "\n<EOH>\n\n";
}

int export_adif(const std::vector<Row>& qsos, const Str& path) {
    Str s = adif_header();
    for (auto& q : qsos) s += qso_to_adif(q);
    if (!u::write_file(path, s)) throw std::runtime_error("Cannot write " + path);
    return (int)qsos.size();
}

Str read_text_file_any(const Str& path) {
    Str raw;
    if (!u::read_file(path, raw)) throw std::runtime_error("Cannot read " + path);
    if (u::starts(raw, "\xEF\xBB\xBF")) raw = raw.substr(3);
    return u::valid_utf8(raw) ? raw : u::latin1_to_utf8(raw);
}
std::vector<AdifRecord> read_adif_raw(const Str& path) { return parse_adif(read_text_file_any(path)); }

static Str dupe_key(const Row& q) {
    return u::upper(u::get(q, "call")) + "|" + u::get(q, "qso_date") + "|" + u::get(q, "time_on").substr(0, 4) + "|" +
           u::lower(u::get(q, "band")) + "|" + u::upper(u::get(q, "mode"));
}

ImportResult import_qsos(LogDB& logdb, std::vector<Row>& qsos, bool skip_dupes, const Row& defaults,
                         std::function<void(int, int)> progress, bool fill_blanks) {
    auto conn = logdb.new_connection();
    struct Ex { long long id; Str logid; };
    std::map<Str, Ex> existing;
    {
        Stmt st(*conn, "SELECT id, call, qso_date, time_on, band, mode, qrz_logid FROM qso");
        while (st.step()) { Row r = st.row(); existing[dupe_key(r)] = {std::stoll(r["id"]), r["qrz_logid"]}; }
    }
    static const std::set<Str> keyset = {"call", "qso_date", "time_on", "band", "mode", "id"};
    ImportResult res;
    int total = (int)qsos.size();
    Tx tx(*conn);
    for (int i = 0; i < total; i++) {
        Row& q = qsos[i];
        if (u::get(q, "call").empty() || u::get(q, "qso_date").empty()) { res.invalid++; continue; }
        for (auto& kv : defaults) if (!kv.second.empty() && u::get(q, kv.first).empty()) q[kv.first] = kv.second;
        Str key = dupe_key(q);
        auto it = existing.find(key);
        if (skip_dupes && it != existing.end()) {
            res.dupes++;
            long long qid = it->second.id;
            if (!u::get(q, "qrz_logid").empty() && it->second.logid.empty() && qid > 0)
                conn->run("UPDATE qso SET qrz_logid=?, qrzcom_qso_upload_status='Y' WHERE id=?", {q["qrz_logid"], qid});
            if (fill_blanks && qid > 0) {
                StrVec sets; Params p;
                for (auto& kv : q) {
                    if (keyset.count(kv.first) || !is_qso_column(kv.first) || kv.second.empty()) continue;
                    Str k = sql_quote_ident(kv.first);
                    sets.push_back(k + " = CASE WHEN COALESCE(" + k + ", '') = '' THEN ? ELSE " + k + " END");
                    p.push_back(kv.second);
                }
                if (!sets.empty()) { p.push_back(qid); conn->run("UPDATE qso SET " + u::join(sets, ", ") + " WHERE id=?", p); }
            }
            continue;
        }
        logdb.add_qso(q, conn.get());
        existing[key] = {-1, u::get(q, "qrz_logid")};
        res.added++;
        if (progress && i % 200 == 0) progress(i, total);
    }
    tx.commit();
    return res;
}

// ---------- field mapping ----------
static const std::regex POTA_RE("^[A-Z0-9]{1,4}-\\d{4,5}(,[A-Z0-9]{1,4}-\\d{4,5})*$");
static const std::regex SOTA_RE("^[A-Z0-9]{1,4}/[A-Z0-9]{2}-\\d{3}$");

std::vector<UnknownField> unknown_fields(const std::vector<AdifRecord>& records) {
    std::map<Str, int> counts;
    std::map<Str, std::map<Str, int>> samples;
    std::map<Str, std::vector<Str>> order;   // first-seen order of values, for stable ties
    for (auto& r : records) {
        for (auto& kv : r) {
            Str v = u::trim(kv.second);
            Str lk = u::lower(kv.first);
            bool copyable = COPYABLE.count(lk) > 0;
            if (v.empty() || (is_qso_column(lk) && !copyable) || IMPORT_ALIASES.count(kv.first) ||
                kv.first == "SIG" || kv.first == "SIG_INFO" || kv.first == "MY_SIG" || kv.first == "MY_SIG_INFO")
                continue;
            counts[kv.first]++;
            if (samples[kv.first][v]++ == 0) order[kv.first].push_back(v);
        }
    }
    std::vector<UnknownField> out;
    for (auto& kv : counts) {
        UnknownField f;
        f.field = kv.first; f.count = kv.second;
        std::vector<std::pair<Str, int>> all;
        for (auto& v : order[kv.first]) all.push_back({v, samples[kv.first][v]});
        std::stable_sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.second > b.second; });
        for (size_t i = 0; i < all.size() && i < 4; i++) f.top.push_back(all[i]);
        std::vector<Str> vals;
        for (size_t i = 0; i < all.size() && i < 50; i++) vals.push_back(u::replace_all(u::upper(all[i].first), " ", ""));
        int np = 0, ns = 0;
        for (auto& v : vals) { if (std::regex_match(v, POTA_RE)) np++; if (std::regex_match(v, SOTA_RE)) ns++; }
        if (!vals.empty() && np >= 0.8 * vals.size()) f.suggestion = "pota_ref";
        else if (!vals.empty() && ns >= 0.8 * vals.size()) f.suggestion = "sota_ref";
        f.stored = is_qso_column(u::lower(kv.first));
        out.push_back(f);
    }
    std::stable_sort(out.begin(), out.end(), [](const UnknownField& a, const UnknownField& b) {
        bool ao = u::starts(a.field, "OTHER"), bo = u::starts(b.field, "OTHER");
        if (ao != bo) return ao;
        if (ao) return a.field < b.field;
        return a.count > b.count;
    });
    return out;
}

std::vector<Row> apply_field_map(const std::vector<AdifRecord>& records, const std::map<Str, Str>& mapping) {
    std::vector<std::pair<Str, Str>> active;
    for (auto& kv : mapping) if (!kv.second.empty()) active.push_back(kv);
    std::vector<Row> qsos;
    for (auto& rec : records) {
        Row q = record_to_qso(rec);
        for (auto& [fld, target] : active) {
            auto it = rec.find(fld);
            Str v = it == rec.end() ? "" : u::trim(it->second);
            if (v.empty()) continue;
            if (target == MAP_NOTES) {
                Str n = u::get(q, "notes");
                q["notes"] = (n.empty() ? "" : n + "\n") + u::title(fld) + ": " + v;
            } else if (target == MAP_COMMENT) {
                Str c = u::get(q, "comment");
                q["comment"] = (c.empty() ? "" : c + " ") + v;
            } else if (REF_COLUMNS.count(target)) {
                StrVec have = u::split(u::get(q, target), ',', true);
                Str up = u::upper(v);
                for (auto& ch : up) if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') ch = ',';
                for (auto& x : u::split(up, ',', true))
                    if (std::find(have.begin(), have.end(), x) == have.end()) have.push_back(x);
                q[target] = u::join(have, ",");
            } else if (u::get(q, target).empty()) {
                q[target] = v;
            }
        }
        qsos.push_back(q);
    }
    return qsos;
}
