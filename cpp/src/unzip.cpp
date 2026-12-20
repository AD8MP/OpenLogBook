#include "unzip.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace {
[[noreturn]] void bad(const char* why) { throw std::runtime_error(Str("The zip file is damaged or not supported: ") + why); }

struct Entry { Str name; unsigned flags = 0, method = 0; uint32_t crc = 0, packed = 0, size = 0, offset = 0; };

uint32_t le16(const uint8_t* p) { return p[0] | p[1] << 8; }
uint32_t le32(const uint8_t* p) { return le16(p) | le16(p + 2) << 16; }

std::ifstream open_zip(const Str& zip) {
    std::ifstream f(std::filesystem::path(u::W(zip)), std::ios::binary);
    if (!f) throw std::runtime_error("Cannot read " + zip);
    return f;
}
std::vector<uint8_t> read_at(std::ifstream& f, uint64_t pos, size_t n) {
    std::vector<uint8_t> b(n);
    f.clear();
    f.seekg((std::streamoff)pos);
    if (n && !f.read((char*)b.data(), (std::streamsize)n)) bad("it ends too early");
    return b;
}

std::vector<Entry> directory(std::ifstream& f) {
    f.seekg(0, std::ios::end);
    uint64_t len = (uint64_t)std::max<std::streamoff>(0, f.tellg());
    size_t n = (size_t)std::min<uint64_t>(len, 22 + 65535);   // the end record is followed by at most a 64 KB comment
    if (n < 22) bad("it is too short");
    auto tail = read_at(f, len - n, n);
    size_t e = n - 22 + 1;
    while (e-- > 0) if (le32(&tail[e]) == 0x06054b50) break;
    if (e == (size_t)-1) bad("no list of files");
    uint32_t count = le16(&tail[e + 10]), size = le32(&tail[e + 12]), start = le32(&tail[e + 16]);
    if (count == 0xFFFF || start == 0xFFFFFFFF) bad("over 4 GB");
    if ((uint64_t)start + size > len) bad("bad list of files");
    auto d = read_at(f, start, size);
    std::vector<Entry> out;
    size_t p = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (p + 46 > d.size() || le32(&d[p]) != 0x02014b50) bad("bad list of files");
        Entry x;
        x.flags = le16(&d[p + 8]); x.method = le16(&d[p + 10]);
        x.crc = le32(&d[p + 16]); x.packed = le32(&d[p + 20]); x.size = le32(&d[p + 24]);
        x.offset = le32(&d[p + 42]);
        size_t nl = le16(&d[p + 28]), skip = le16(&d[p + 30]) + le16(&d[p + 32]);
        if (p + 46 + nl + skip > d.size()) bad("bad list of files");
        x.name.assign((const char*)&d[p + 46], nl);
        p += 46 + nl + skip;
        out.push_back(x);
    }
    return out;
}

// Where the unpacked bytes go: keeps the last 32 KB for back references, counts and checksums as it writes.
class Sink {
public:
    Sink(std::ostream& f, uint64_t limit) : f_(f), buf_(KEEP + ROOM), limit_(limit) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table_[i] = c;
        }
    }
    void put(uint8_t b) { if (n_ == buf_.size()) flush(); buf_[n_++] = b; }
    void copy(size_t dist, size_t len) {
        if (dist > n_) bad("bad back reference");
        while (len--) {
            if (n_ == buf_.size()) flush();
            buf_[n_] = buf_[n_ - dist];
            n_++;
        }
    }
    void flush() {
        for (size_t i = done_; i < n_; i++) crc_ = table_[(crc_ ^ buf_[i]) & 0xFF] ^ (crc_ >> 8);
        total_ += n_ - done_;
        if (total_ > limit_) bad("a file is larger than it says");
        if (n_ > done_ && !f_.write((const char*)&buf_[done_], (std::streamsize)(n_ - done_)))
            throw std::runtime_error("Could not write the unpacked file. Is the disk full?");
        size_t keep = std::min(n_, KEEP);
        std::memmove(buf_.data(), &buf_[n_ - keep], keep);
        n_ = done_ = keep;
    }
    uint64_t total() const { return total_; }
    uint32_t crc() const { return ~crc_; }
private:
    static constexpr size_t KEEP = 32768, ROOM = 1 << 20;
    std::ostream& f_;
    std::vector<uint8_t> buf_;
    size_t n_ = 0, done_ = 0;
    uint64_t total_ = 0, limit_;
    uint32_t crc_ = 0xFFFFFFFFu;
    std::array<uint32_t, 256> table_{};
};

// The packed bytes of one member, read in pieces and taken out bit by bit.
class Bits {
public:
    Bits(std::istream& f, uint64_t left) : f_(f), buf_(1 << 18), left_(left) {}
    uint32_t peek(int n) { need(n); return (uint32_t)(hold_ & ((1ull << n) - 1)); }
    void drop(int n) { if (n > have_) bad("it ends too early"); hold_ >>= n; have_ -= n; }
    uint32_t get(int n) { uint32_t v = peek(n); drop(n); return v; }
    void to_byte() { drop(have_ & 7); }
private:
    void need(int n) {   // past the end the missing bits read as 0; drop() then refuses to use them
        while (have_ < n) {
            if (pos_ == end_) {
                size_t want = (size_t)std::min<uint64_t>(left_, buf_.size());
                if (!want) return;
                if (!f_.read((char*)buf_.data(), (std::streamsize)want)) bad("it ends too early");
                left_ -= want; pos_ = 0; end_ = want;
            }
            hold_ |= (uint64_t)buf_[pos_++] << have_;
            have_ += 8;
        }
    }
    std::istream& f_;
    std::vector<uint8_t> buf_;
    uint64_t left_, hold_ = 0;
    size_t pos_ = 0, end_ = 0;
    int have_ = 0;
};

class Huffman {
public:
    void build(const uint8_t* len, int n) {
        std::array<int, 16> count{}, next{};
        for (int i = 0; i < n; i++) count[len[i]]++;
        count[0] = 0;
        int left = 1, code = 0;
        for (int b = 1; b < 16; b++) {
            left = left * 2 - count[b];
            if (left < 0) bad("bad code table");
            next[b] = code = (code + count[b - 1]) << 1;
        }
        table_.assign(1 << 15, 0);
        for (int i = 0; i < n; i++) {
            int b = len[i];
            if (!b) continue;
            int c = next[b]++, rev = 0;
            for (int k = 0; k < b; k++) rev |= (c >> k & 1) << (b - 1 - k);
            for (int k = rev; k < 1 << 15; k += 1 << b) table_[k] = (uint16_t)(i << 4 | b);
        }
    }
    int read(Bits& in) const {
        unsigned v = table_[in.peek(15)];
        if (!v) bad("bad code");
        in.drop(v & 15);
        return (int)(v >> 4);
    }
private:
    std::vector<uint16_t> table_;
};

void inflate(Bits& in, Sink& out) {
    static const uint16_t LBASE[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                       67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t LEXTRA[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t DBASE[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769,
                                       1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t ORDER[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    Huffman lit, dist;
    for (bool last = false; !last;) {
        last = in.get(1);
        unsigned type = in.get(2);
        if (type == 0) {
            in.to_byte();
            unsigned n = in.get(16), inv = in.get(16);
            if ((n ^ inv) != 0xFFFF) bad("bad block");
            while (n--) out.put((uint8_t)in.get(8));
            continue;
        }
        uint8_t len[320] = {0};
        if (type == 1) {
            for (int i = 0; i < 288; i++) len[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            lit.build(len, 288);
            std::fill(len, len + 30, (uint8_t)5);
            dist.build(len, 30);
        } else if (type == 2) {
            int nl = in.get(5) + 257, nd = in.get(5) + 1, nc = in.get(4) + 4;
            if (nl > 286 || nd > 30) bad("bad code table");
            uint8_t cl[19] = {0};
            for (int i = 0; i < nc; i++) cl[ORDER[i]] = (uint8_t)in.get(3);
            Huffman codes;
            codes.build(cl, 19);
            for (int i = 0; i < nl + nd;) {
                int s = codes.read(in);
                if (s < 16) { len[i++] = (uint8_t)s; continue; }
                if (s == 16 && !i) bad("bad code table");
                uint8_t v = s == 16 ? len[i - 1] : 0;
                int rep = s == 16 ? 3 + in.get(2) : s == 17 ? 3 + in.get(3) : 11 + in.get(7);
                if (i + rep > nl + nd) bad("bad code table");
                while (rep--) len[i++] = v;
            }
            lit.build(len, nl);
            dist.build(len + nl, nd);
        } else bad("bad block");
        for (;;) {
            int s = lit.read(in);
            if (s < 256) { out.put((uint8_t)s); continue; }
            if (s == 256) break;
            if ((s -= 257) > 28) bad("bad code");
            size_t n = LBASE[s] + in.get(LEXTRA[s]);
            int d = dist.read(in);
            if (d > 29) bad("bad code");
            out.copy(DBASE[d] + in.get(d < 4 ? 0 : d / 2 - 1), n);
        }
    }
}
}  // namespace

Str inflate_bytes(const Str& packed) {
    std::istringstream src(packed);
    std::ostringstream dst;
    Sink out(dst, 1ull << 31);
    Bits in(src, packed.size());
    inflate(in, out);
    out.flush();
    return dst.str();
}

StrVec zip_names(const Str& zip) {
    auto f = open_zip(zip);
    StrVec out;
    for (auto& e : directory(f)) out.push_back(e.name);
    return out;
}

void zip_extract(const Str& zip, const Str& member, const Str& dest) {
    auto f = open_zip(zip);
    auto dir = directory(f);
    auto e = std::find_if(dir.begin(), dir.end(), [&](const Entry& x) { return x.name == member; });
    if (e == dir.end()) throw std::runtime_error(member + " not found in " + u::basename(zip));
    if (e->flags & 1) bad("it has a password");
    if (e->method != 0 && e->method != 8) bad("unknown compression");
    auto h = read_at(f, e->offset, 30);
    if (le32(&h[0]) != 0x04034b50) bad("bad file header");
    f.seekg((std::streamoff)((uint64_t)e->offset + 30 + le16(&h[26]) + le16(&h[28])));
    std::ofstream o(std::filesystem::path(u::W(dest)), std::ios::binary | std::ios::trunc);
    if (!o) throw std::runtime_error("Cannot write " + dest);
    Sink out(o, e->size);
    Bits in(f, e->packed);
    if (e->method == 8) inflate(in, out);
    else for (uint32_t i = 0; i < e->packed; i++) out.put((uint8_t)in.get(8));
    out.flush();
    o.close();
    if (!o) throw std::runtime_error("Could not write the unpacked file. Is the disk full?");
    if (out.total() != e->size || out.crc() != e->crc) bad("the checksum is wrong");
}
