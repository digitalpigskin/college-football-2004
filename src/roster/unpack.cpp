#include "roster/unpack.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string_view>

namespace roster {

namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t kMaxFile = 64u << 20;    // no save or memory card is larger
constexpr size_t kMaxTotal = 256u << 20;  // everything unpacked from one file

uint32_t Le16(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8; }
uint32_t Le32(const uint8_t* p) { return Le16(p) | Le16(p + 2) << 16; }
uint32_t Be16(const uint8_t* p) { return uint32_t(p[0]) << 8 | p[1]; }

// a NUL-padded name of at most n bytes, printable characters only: it is shown and logged
std::string Name(const uint8_t* p, size_t n) {
    std::string s;
    for (size_t i = 0; i < n && p[i]; i++) s += p[i] >= 0x20 && p[i] < 0x7F ? char(p[i]) : '?';
    return s;
}

// ---- DEFLATE ----

struct Bits {
    const uint8_t* p;
    size_t n, at = 0;
    uint32_t hold = 0, count = 0;
    bool bad = false;
    uint32_t Get(uint32_t want) {
        while (count < want) {
            if (at >= n) {
                bad = true;
                return 0;
            }
            hold |= uint32_t(p[at++]) << count;
            count += 8;
        }
        const uint32_t v = hold & ((1u << want) - 1);
        hold >>= want, count -= want;
        return v;
    }
};

struct Huffman {
    uint16_t count[16] = {}, symbol[288] = {};
    // false for lengths that name more codes than there are
    bool Build(const uint8_t* lengths, uint32_t n) {
        std::fill(std::begin(count), std::end(count), uint16_t(0));
        for (uint32_t i = 0; i < n; i++) count[lengths[i]]++;
        count[0] = 0;
        int left = 1;
        for (int len = 1; len < 16; len++)
            if ((left = left * 2 - count[len]) < 0) return false;
        uint16_t at[16] = {};
        for (int len = 1; len < 15; len++) at[len + 1] = uint16_t(at[len] + count[len]);
        for (uint32_t i = 0; i < n; i++)
            if (lengths[i]) symbol[at[lengths[i]]++] = uint16_t(i);
        return true;
    }
    int Decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= int(b.Get(1));
            if (b.bad) return -1;
            if (code - count[len] < first) return symbol[index + code - first];
            index += count[len], first = (first + count[len]) << 1, code <<= 1;
        }
        return -1;
    }
};

// ---- containers ----

bool IsZip(const Bytes& f) { return f.size() >= 22 && std::memcmp(f.data(), "PK\3\4", 4) == 0; }

bool Zip(const Bytes& f, std::vector<SaveBlob>& out, std::string& error) {
    size_t end = f.size() - 22;  // the end record, before a comment of at most 64 KiB
    const size_t stop = f.size() > 22 + 0xFFFF ? f.size() - 22 - 0xFFFF : 0;
    while (std::memcmp(f.data() + end, "PK\5\6", 4) != 0) {
        if (end == stop) {
            error = "the .zip file is damaged or not complete";
            return false;
        }
        end--;
    }
    const uint32_t entries = Le16(f.data() + end + 10);
    size_t at = Le32(f.data() + end + 16), total = 0;
    bool skipped = false;
    for (uint32_t i = 0; i < entries; i++) {
        if (at + 46 > f.size() || std::memcmp(f.data() + at, "PK\1\2", 4) != 0) {
            error = "the .zip file's list is damaged";
            return false;
        }
        const uint8_t* h = f.data() + at;
        const uint32_t flags = Le16(h + 8), method = Le16(h + 10);
        const size_t packed = Le32(h + 20), size = Le32(h + 24), name_len = Le16(h + 28), local = Le32(h + 42);
        const size_t next = at + 46 + name_len + Le16(h + 30) + Le16(h + 32);
        if (next > f.size()) {
            error = "the .zip file's list is damaged";
            return false;
        }
        std::string name = Name(h + 46, name_len);
        at = next;
        if (name.empty() || name.back() == '/' || size == 0) continue;
        if ((flags & 1) || (method != 0 && method != 8) || size > kMaxFile || total + size > kMaxTotal) {
            skipped = true;
            continue;
        }
        if (local + 30 > f.size() || std::memcmp(f.data() + local, "PK\3\4", 4) != 0) {
            error = "\"" + name + "\" in the .zip file is damaged";
            return false;
        }
        const size_t data = local + 30 + Le16(f.data() + local + 26) + Le16(f.data() + local + 28);
        SaveBlob b;
        const bool fits = data <= f.size() && packed <= f.size() - data;
        if (fits && method == 0 && packed == size) b.bytes.assign(f.begin() + ptrdiff_t(data), f.begin() + ptrdiff_t(data + size));
        else if (!fits || method == 0 || !Inflate(f.data() + data, packed, size, b.bytes)) {
            error = "\"" + name + "\" in the .zip file is damaged";
            return false;
        }
        total += size;
        b.name = std::move(name);
        out.push_back(std::move(b));
    }
    if (out.empty()) {
        error = skipped ? "the .zip file is locked with a password or packed in a way this can't read; unpack it first"
                        : "the .zip file is empty";
        return false;
    }
    return true;
}

constexpr char kMaxMagic[] = "Ps2PowerSave";
constexpr size_t kMaxHeader = 0x5C;

bool IsMax(const Bytes& f) { return f.size() > kMaxHeader && std::memcmp(f.data(), kMaxMagic, 12) == 0; }

// magic 12, CRC 4, folder name 32, icon title 32, packed size, file count, unpacked size; then the packed files, each
// a size, a 32-byte name and the bytes, padded so that the next one's bytes start on 16
bool Max(const Bytes& f, std::vector<SaveBlob>& out, std::string& error) {
    const std::string folder = Name(f.data() + 0x10, 32);
    const size_t files = Le32(f.data() + 0x54), size = Le32(f.data() + 0x58);
    Bytes all;
    // the packed size counts from its own place; a file that ends early is a download that stopped
    if (Le32(f.data() + 0x50) > f.size() - 0x58) {
        error = "the .max file is cut short; download or copy it again";
        return false;
    }
    if (size > kMaxFile || !Lzari(f.data() + kMaxHeader, f.size() - kMaxHeader, size, all)) {
        error = "the .max file is damaged";
        return false;
    }
    size_t at = 0;
    for (size_t i = 0; i < files && at + 36 <= all.size(); i++) {
        const size_t n = Le32(all.data() + at);
        if (n > all.size() - at - 36) {
            error = "the .max file is damaged";
            return false;
        }
        out.push_back({folder + "/" + Name(all.data() + at + 4, 32),
                       Bytes(all.begin() + ptrdiff_t(at + 36), all.begin() + ptrdiff_t(at + 36 + n))});
        at += 36 + n;
        at = ((at + 8 + 15) & ~size_t(15)) - 8;
    }
    return true;
}

// ---- a whole PS2 memory card ----

constexpr char kPs2Magic[] = "Sony PS2 Memory Card Format ";

bool IsPs2Card(const Bytes& f) { return f.size() > 1u << 20 && std::memcmp(f.data(), kPs2Magic, sizeof kPs2Magic - 1) == 0; }

class Ps2Card {
public:
    explicit Ps2Card(const Bytes& f) : d_(f) {
        if (f.size() % 528 == 0 && f.size() % (1u << 20) != 0) {  // each 512-byte page followed by its 16 check bytes
            d_.clear();
            d_.reserve(f.size() / 528 * 512);
            for (size_t i = 0; i < f.size(); i += 528) d_.insert(d_.end(), f.begin() + ptrdiff_t(i), f.begin() + ptrdiff_t(i + 512));
        }
        const uint8_t* s = d_.data();
        cluster_ = size_t(Le16(s + 0x28)) * Le16(s + 0x2A);
        alloc_ = Le32(s + 0x34), root_ = Le32(s + 0x3C);
        ok_ = Le16(s + 0x28) == 512 && cluster_ == 1024;
    }
    bool Files(std::vector<SaveBlob>& out) const {
        Bytes root;
        if (!ok_ || !Read(root_, SIZE_MAX, root)) return false;
        size_t total = 0;
        Each(root, [&](const uint8_t* e) {
            if (!(Le16(e) & 0x20)) return;
            Bytes dir;
            if (!Read(Le32(e + 0x10), size_t(Le32(e + 4)) * 512, dir)) return;
            const std::string folder = Name(e + 0x40, 32);
            Each(dir, [&](const uint8_t* s) {
                const size_t size = Le32(s + 4);
                if (!(Le16(s) & 0x10) || size > kMaxFile || total + size > kMaxTotal) return;
                SaveBlob b{folder + "/" + Name(s + 0x40, 32), {}};
                if (!Read(Le32(s + 0x10), size, b.bytes) || b.bytes.size() < size) return;
                b.bytes.resize(size);
                total += size;
                out.push_back(std::move(b));
            });
        });
        return true;
    }

private:
    const uint8_t* Cluster(size_t n) const { return n < d_.size() / cluster_ ? d_.data() + n * cluster_ : nullptr; }
    // the allocation table's entry for a cluster: the superblock lists the tables of tables
    bool Next(size_t n, uint32_t& next) const {
        const size_t per = cluster_ / 4, i = n / per;
        if (i / per >= 32) return false;
        const uint8_t* t = Cluster(Le32(d_.data() + 0x50 + 4 * (i / per)));
        if (t) t = Cluster(Le32(t + 4 * (i % per)));
        if (!t) return false;
        next = Le32(t + 4 * (n % per));
        return true;
    }
    // at most `size` bytes' worth of clusters
    bool Read(size_t n, size_t size, Bytes& out) const {
        for (size_t steps = 0; out.size() < size; steps++) {
            const uint8_t* c = Cluster(alloc_ + n);
            uint32_t next = 0;
            if (!c || steps > d_.size() / cluster_ || !Next(n, next)) return false;  // off the card, or a loop
            out.insert(out.end(), c, c + cluster_);
            if (next == 0xFFFFFFFFu || !(next >> 31)) break;
            n = next & 0x7FFFFFFFu;
        }
        return true;
    }
    // the entries in use of a folder, whose first ("."), in the root, says how many there are
    template <typename F>
    static void Each(const Bytes& dir, F f) {
        for (size_t at = 0; at + 512 <= dir.size(); at += 512) {
            const uint8_t* e = dir.data() + at;
            if (!(Le16(e) & 0x8000) || e[0x40] == '.' || !e[0x40]) continue;
            f(e);
        }
    }
    Bytes d_;
    size_t cluster_ = 0, alloc_ = 0, root_ = 0;
    bool ok_ = false;
};

// ---- a whole GameCube memory card ----

constexpr size_t kGcBlock = 0x2000;

// 5 blocks of system area (header, directory, its copy, block map, its copy), then the files; 4 to 128 Mbit
bool IsGcCard(const Bytes& f) {
    const size_t blocks = f.size() / kGcBlock;
    if (f.size() % kGcBlock || blocks < 64 || blocks > 2048 || (blocks & (blocks - 1))) return false;
    return Be16(f.data() + 0x22) * 16 == blocks;  // the header's size in Mbit
}

void GcCard(const Bytes& f, std::vector<SaveBlob>& out) {
    const size_t blocks = f.size() / kGcBlock;
    // of each pair the one written last, by its counter
    const bool dir2 = int16_t(Be16(f.data() + 2 * kGcBlock + 0x1FFA) - Be16(f.data() + kGcBlock + 0x1FFA)) > 0;
    const bool map2 = int16_t(Be16(f.data() + 4 * kGcBlock + 4) - Be16(f.data() + 3 * kGcBlock + 4)) > 0;
    const uint8_t *dir = f.data() + (dir2 ? 2 : 1) * kGcBlock, *map = f.data() + (map2 ? 4 : 3) * kGcBlock;
    for (size_t i = 0; i < 127; i++) {
        const uint8_t* e = dir + i * 64;
        if (e[0] == 0xFF || e[0] == 0) continue;
        size_t block = Be16(e + 0x36), count = Be16(e + 0x38);
        // the game's code first, as a .gci file starts
        SaveBlob b{Name(e, 6) + "/" + Name(e + 8, 32), Bytes(e, e + 64)};
        for (; count > 0 && block >= 5 && block < blocks; count--) {
            b.bytes.insert(b.bytes.end(), f.begin() + ptrdiff_t(block * kGcBlock), f.begin() + ptrdiff_t((block + 1) * kGcBlock));
            block = Be16(map + 0xA + 2 * (block - 5));
        }
        if (count == 0) out.push_back(std::move(b));
    }
}

bool UnpackOne(const Bytes& f, const std::string& name, std::vector<SaveBlob>& out, std::string& error) {
    if (IsMax(f)) return Max(f, out, error);
    if (IsPs2Card(f)) {
        if (Ps2Card(f).Files(out)) return true;
        error = "the memory card image is damaged";
        return false;
    }
    if (IsGcCard(f)) {
        GcCard(f, out);
        return true;
    }
    out.push_back({name, f});
    return true;
}

}  // namespace

bool Inflate(const uint8_t* data, size_t n, size_t size, std::vector<uint8_t>& out) {
    static const uint16_t kLen[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t kLenBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t kDist[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t kDistBits[] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    out.clear();
    Bits b{data, n};
    for (bool last = false; !last;) {
        last = b.Get(1) != 0;
        const uint32_t type = b.Get(2);
        if (b.bad || type == 3) return false;
        if (type == 0) {
            b.hold = b.count = 0;
            if (b.at + 4 > n) return false;
            const size_t len = Le16(data + b.at);
            if ((len ^ 0xFFFF) != Le16(data + b.at + 2) || len > n - b.at - 4 || len > size - out.size()) return false;
            out.insert(out.end(), data + b.at + 4, data + b.at + 4 + len);
            b.at += 4 + len;
            continue;
        }
        uint8_t lengths[320] = {};
        uint32_t nlen = 288, ndist = 30;
        if (type == 1) {
            for (uint32_t i = 0; i < 288; i++) lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            for (uint32_t i = 0; i < 30; i++) lengths[288 + i] = 5;
        } else {
            static const uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            nlen = b.Get(5) + 257, ndist = b.Get(5) + 1;
            const uint32_t ncode = b.Get(4) + 4;
            if (b.bad || nlen > 286 || ndist > 30) return false;
            uint8_t cl[19] = {};
            for (uint32_t i = 0; i < ncode; i++) cl[kOrder[i]] = uint8_t(b.Get(3));
            Huffman codes;
            if (b.bad || !codes.Build(cl, 19)) return false;
            for (uint32_t i = 0; i < nlen + ndist;) {
                const int s = codes.Decode(b);
                if (s < 0) return false;
                if (s < 16) {
                    lengths[i++] = uint8_t(s);
                    continue;
                }
                if (s == 16 && i == 0) return false;
                const uint8_t v = s == 16 ? lengths[i - 1] : uint8_t(0);
                const uint32_t rep = s == 16 ? 3 + b.Get(2) : s == 17 ? 3 + b.Get(3) : 11 + b.Get(7);
                if (b.bad || i + rep > nlen + ndist) return false;
                for (uint32_t k = 0; k < rep; k++) lengths[i++] = v;
            }
        }
        Huffman lit, dist;
        if (!lit.Build(lengths, nlen) || !dist.Build(lengths + nlen, ndist)) return false;
        for (;;) {
            const int s = lit.Decode(b);
            if (s < 0 || s > 285) return false;
            if (s == 256) break;
            if (s < 256) {
                if (out.size() >= size) return false;
                out.push_back(uint8_t(s));
                continue;
            }
            const size_t len = kLen[s - 257] + b.Get(kLenBits[s - 257]);
            const int ds = dist.Decode(b);
            if (ds < 0 || ds > 29) return false;
            const size_t back = kDist[ds] + b.Get(kDistBits[ds]);
            if (b.bad || back > out.size() || len > size - out.size()) return false;
            for (size_t k = 0; k < len; k++) out.push_back(out[out.size() - back]);
        }
    }
    return out.size() == size;
}

// Haruhiko Okumura's LZARI: LZSS over a 4096-byte window of spaces, coded with an adaptive arithmetic coder
bool Lzari(const uint8_t* data, size_t n, size_t size, std::vector<uint8_t>& out) {
    constexpr int N = 4096, F = 60, kThreshold = 2, kChars = 256 - kThreshold + F;
    constexpr uint32_t Q1 = 1u << 15, Q2 = 2 * Q1, Q3 = 3 * Q1, Q4 = 4 * Q1, kMaxCum = Q1 - 1;
    struct State {
        int sym_to_char[kChars + 1] = {};
        uint32_t freq[kChars + 1] = {}, cum[kChars + 1] = {}, pos[N + 1] = {};
        uint8_t text[N];
    };
    auto st = std::make_unique<State>();
    State& s = *st;
    for (int i = kChars; i >= 1; i--) s.sym_to_char[i] = i - 1, s.freq[i] = 1, s.cum[i - 1] = s.cum[i] + 1;
    for (int i = N; i >= 1; i--) s.pos[i - 1] = s.pos[i] + 10000 / uint32_t(i + 200);
    std::memset(s.text, ' ', N);

    size_t bit = 0;
    const size_t bits = n * 8, slack = bits + 64;  // the coder reads a little past its last bit
    auto get = [&]() -> uint32_t {
        const uint32_t v = bit < bits ? (data[bit >> 3] >> (7 - (bit & 7))) & 1 : 0;
        bit++;
        return v;
    };
    uint32_t low = 0, high = Q4, value = 0;
    for (int i = 0; i < 17; i++) value = 2 * value + get();
    auto narrow = [&](uint32_t hi, uint32_t lo, uint32_t total) {
        const uint32_t range = high - low;
        high = low + uint32_t(uint64_t(range) * hi / total);
        low += uint32_t(uint64_t(range) * lo / total);
        for (;;) {
            if (low >= Q2) value -= Q2, low -= Q2, high -= Q2;
            else if (low >= Q1 && high <= Q3) value -= Q1, low -= Q1, high -= Q1;
            else if (high > Q2) break;
            low *= 2, high *= 2, value = 2 * value + get();
        }
    };
    auto target = [&](uint32_t total) { return uint32_t((uint64_t(value - low + 1) * total - 1) / (high - low)); };

    out.clear();
    out.reserve(size);
    int r = N - F;
    auto put = [&](uint8_t c) { out.push_back(c), s.text[r] = c, r = (r + 1) & (N - 1); };
    while (out.size() < size) {
        if (bit > slack || value < low || value >= high) return false;
        const uint32_t x = target(s.cum[0]);
        int sym = 1;  // the first symbol whose range starts at or below x
        for (int j = kChars; sym < j;) {
            const int k = (sym + j) / 2;
            if (s.cum[k] > x) sym = k + 1;
            else j = k;
        }
        narrow(s.cum[sym - 1], s.cum[sym], s.cum[0]);
        const int ch = s.sym_to_char[sym];
        // the model: halve the counts when full, keep symbols in order of count
        if (s.cum[0] >= kMaxCum) {
            uint32_t c = 0;
            for (int i = kChars; i > 0; i--) s.cum[i] = c, c += s.freq[i] = (s.freq[i] + 1) >> 1;
            s.cum[0] = c;
        }
        int i = sym;
        while (s.freq[i] == s.freq[i - 1]) i--;
        std::swap(s.sym_to_char[i], s.sym_to_char[sym]);
        s.freq[i]++;
        while (--i >= 0) s.cum[i]++;
        if (ch < 256) {
            put(uint8_t(ch));
            continue;
        }
        if (value < low || value >= high) return false;
        const uint32_t y = target(s.pos[0]);
        int p = 1;
        for (int j = N; p < j;) {
            const int k = (p + j) / 2;
            if (s.pos[k] > y) p = k + 1;
            else j = k;
        }
        p--;
        narrow(s.pos[p], s.pos[p + 1], s.pos[0]);
        const int from = (r - p - 1) & (N - 1);
        for (int k = 0; k < ch - 255 + kThreshold && out.size() < size; k++) put(s.text[(from + k) & (N - 1)]);
    }
    return true;
}

bool Unpack(const std::vector<uint8_t>& file, std::vector<SaveBlob>& out, std::string& error) {
    out.clear();
    if (!IsZip(file)) return UnpackOne(file, "", out, error);
    std::vector<SaveBlob> entries;
    if (!Zip(file, entries, error)) return false;
    std::string first_error;
    for (const SaveBlob& e : entries) {  // one bad file in an archive does not hide the others
        std::string why;
        if (!UnpackOne(e.bytes, e.name, out, why) && first_error.empty()) first_error = why;
    }
    if (out.empty()) error = first_error.empty() ? "nothing in the .zip file could be read" : first_error;
    return !out.empty();
}

}  // namespace roster
