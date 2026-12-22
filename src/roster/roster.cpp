#include "roster/roster.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <ctime>
#include <fstream>
#include <istream>
#include <iterator>
#include <map>
#include <ostream>
#include <set>
#include <sstream>
#include <system_error>
#include <tuple>

#include "kernel/crypto.h"
#include "kernel/disc.h"
#include "roster/unpack.h"

namespace roster {

namespace fs = std::filesystem;

namespace {

// a path as UTF-8 text: path::string() is the ANSI code page on Windows, and throws for what it cannot hold
std::string U8(const fs::path& p) {
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

uint32_t U32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
void Put32(uint8_t* p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = uint8_t(v >> (8 * i)); }
void Put16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }

constexpr uint8_t kDbMagic[4] = {'D', 'B', 0, 8};
constexpr size_t kDbHeader = 24;
constexpr size_t kTableHeader = 40;
constexpr size_t kFieldDef = 16;
constexpr size_t kIndexDef = 16;
constexpr uint32_t kNoRecords = 0x10;  // table flag: its record slots are not in the file
constexpr uint32_t kMoreData = 0x40;   // table flag: text follows the record slots, up to the next table

// Rost-Rost1 (docs/roster-format.md)
constexpr size_t kSaveSigAt = 0x11;
constexpr size_t kSaveDbAt = 0x25;
constexpr char kSaveName[] = "Rost1";
constexpr char kSaveFolder[] = "F02F301C3DB7";
constexpr char kSaveFile[] = "Rost-Rost1";

const char* const kPositions[] = {"QB", "HB", "FB", "WR", "TE", "LT", "LG", "C", "RG", "RT", "LE",
                                  "RE", "DT", "LOLB", "MLB", "ROLB", "CB", "FS", "SS", "K", "P"};
const char* const kYears[] = {"FR", "SO", "JR", "SR"};

// the HMAC-SHA1 the game signs saves with; on the recomp its key is 16 zero bytes (docs/roster-format.md)
void Sign(const uint8_t* data, size_t size, uint8_t out[20]) {
    static const uint8_t key[16] = {};
    crypto::Hmac(key, sizeof key, data, size, nullptr, 0, out);
}

std::string Lower(std::string_view s) {
    std::string o(s);
    for (char& c : o) c = char(std::tolower(uint8_t(c)));
    return o;
}

std::string Trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(uint8_t(s[a]))) a++;
    while (b > a && std::isspace(uint8_t(s[b - 1]))) b--;
    return std::string(s.substr(a, b - a));
}

bool ParseUint(const std::string& s, uint32_t& out) {
    if (s.empty() || s.size() > 6) return false;
    uint32_t v = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        v = v * 10 + uint32_t(c - '0');
    }
    out = v;
    return true;
}

// a file in dir, any case
fs::path FindCi(const fs::path& dir, std::string_view name) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return {};
    const std::string want = Lower(name);
    for (const auto& e : fs::directory_iterator(dir, ec))
        if (Lower(U8(e.path().filename())) == want) return e.path();
    return {};
}

bool ReadFile(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool WriteFileAtomic(const fs::path& p, const void* data, size_t size, std::string& error) {
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f || !f.write(static_cast<const char*>(data), std::streamsize(size))) {
            error = "cannot write " + U8(tmp);
            return false;
        }
    }
    std::error_code ec;
    fs::rename(tmp, p, ec);
    if (ec) {
        error = "cannot replace " + U8(p) + ": " + ec.message();
        return false;
    }
    return true;
}

// the "DB" block at buf[at...], bounds checked
bool ParseAt(const std::vector<uint8_t>& buf, size_t at, Db& db, std::string& error) {
    if (at + kDbHeader > buf.size()) {
        error = "truncated database";
        return false;
    }
    const size_t size = U32(buf.data() + at + 8);
    if (size < kDbHeader || at + size > buf.size()) {
        error = "database size out of range";
        return false;
    }
    return db.Parse(buf.data() + at, size, error);
}

// a TERF container's entry: "TERF", header size; at that offset "DIR1", directory size, then (offset, size)
// pairs counted from the end of the directory
bool TerfEntry(const std::vector<uint8_t>& buf, uint32_t index, std::vector<uint8_t>& out) {
    if (buf.size() < 16 || std::memcmp(buf.data(), "TERF", 4) != 0) return false;
    const size_t dir = U32(buf.data() + 4);
    if (dir + 8 > buf.size() || std::memcmp(buf.data() + dir, "DIR1", 4) != 0) return false;
    const size_t dir_size = U32(buf.data() + dir + 4);
    const size_t entry = dir + 8 + size_t(index) * 8;
    if (entry + 8 > dir + dir_size || dir + dir_size > buf.size()) return false;
    const size_t off = dir + dir_size + U32(buf.data() + entry), size = U32(buf.data() + entry + 4);
    if (off + size > buf.size()) return false;
    out.assign(buf.begin() + std::ptrdiff_t(off), buf.begin() + std::ptrdiff_t(off + size));
    return true;
}

// the per-team databases of ROSTPS2.DAT, in disc order
bool TeamDbs(const DiscData& disc, std::vector<Db>& out, std::string& error) {
    out.clear();
    for (size_t at : FindDbs(disc.roster_dat, {"PLAY", "DCHT"})) {
        Db db;
        if (!ParseAt(disc.roster_dat, at, db, error)) return false;
        out.push_back(std::move(db));
    }
    if (out.empty()) {
        error = "no team rosters in Data/ROSTPS2.DAT";
        return false;
    }
    return true;
}

struct PlayFields {
    const Field *first = nullptr, *last = nullptr, *team = nullptr, *jersey = nullptr, *pos = nullptr, *year = nullptr,
                *height = nullptr, *weight = nullptr;
    bool Bind(const Table& t, std::string& error) {
        first = t.Find("PFNA"), last = t.Find("PLNA"), team = t.Find("TGID"), jersey = t.Find("PJEN"), pos = t.Find("PPOS");
        year = t.Find("PYER"), height = t.Find("PHGT"), weight = t.Find("PWGT");
        if (first && last && team && jersey && pos && year && height && weight && first->type == 0 && last->type == 0) return true;
        error = "the player table lacks a field this tool needs";
        return false;
    }
};

// the game's empty roster database and the players' and teams' fields in it
struct EmptyRoster {
    Db db;
    const Table *trmp = nullptr, *dcht = nullptr, *play = nullptr;
    const Field *trmp_team = nullptr, *trmp_index = nullptr;
    PlayFields pf;
    bool Load(const DiscData& disc, std::string& error) {
        const std::vector<size_t> at = FindDbs(disc.template_dat, {"TRMP", "DCHT", "PLAY"});
        if (at.empty()) {
            error = "no roster template in Data/TEMPLATE.DAT";
            return false;
        }
        if (!ParseAt(disc.template_dat, at[0], db, error)) return false;
        trmp = db.Find("TRMP"), dcht = db.Find("DCHT"), play = db.Find("PLAY");
        if (!trmp || !dcht || !play || !pf.Bind(*play, error)) {
            if (error.empty()) error = "unexpected roster template";
            return false;
        }
        trmp_team = trmp->Find("TGID"), trmp_index = trmp->Find("TRID");
        if (!trmp_team || !trmp_index) {
            error = "unexpected team table";
            return false;
        }
        return true;
    }
};

using Records = std::vector<std::vector<uint8_t>>;

// the save file around its databases: the save's name and its signature, each database and its signature, zeros up to a
// multiple of 16 KiB and at least `least` bytes, and theirs
std::vector<uint8_t> WrapSave(std::string_view name, const std::vector<std::vector<uint8_t>>& dbs, size_t least = 0) {
    size_t pad = kSaveDbAt;
    for (const auto& db : dbs) pad += db.size() + 20;
    std::vector<uint8_t> save(std::max(least, (pad + 20 + 0x3FFF) & ~size_t(0x3FFF)), 0);
    std::memcpy(save.data(), name.data(), std::min(name.size(), kSaveSigAt - 1));
    Sign(reinterpret_cast<const uint8_t*>(name.data()), name.size(), save.data() + kSaveSigAt);
    size_t at = kSaveDbAt;
    for (const auto& db : dbs) {
        std::memcpy(save.data() + at, db.data(), db.size());
        Sign(db.data(), db.size(), save.data() + at + db.size());
        at += db.size() + 20;
    }
    Sign(save.data() + pad, save.size() - 20 - pad, save.data() + save.size() - 20);
    return save;
}

// the complete save file around the empty database, filled: teams in order, depth chart, players
bool MakeSave(EmptyRoster& r, const std::vector<uint32_t>& team_ids, const Records& depth, const Records& players,
              std::vector<uint8_t>& save) {
    for (size_t i = 0; i < team_ids.size(); i++) {
        uint8_t* rec = r.db.Record(*r.trmp, uint32_t(i));
        std::memset(rec, 0, r.trmp->record_bytes);
        SetInt(rec, *r.trmp_team, team_ids[i]);
        SetInt(rec, *r.trmp_index, uint32_t(i));
    }
    for (size_t i = 0; i < depth.size(); i++) std::memcpy(r.db.Record(*r.dcht, uint32_t(i)), depth[i].data(), r.dcht->record_bytes);
    for (size_t i = 0; i < players.size(); i++) std::memcpy(r.db.Record(*r.play, uint32_t(i)), players[i].data(), r.play->record_bytes);
    r.db.SetCount(*r.trmp, uint32_t(team_ids.size()));
    r.db.SetCount(*r.dcht, uint32_t(depth.size()));
    r.db.SetCount(*r.play, uint32_t(players.size()));
    r.db.RefreshCrcs();
    save = WrapSave(kSaveName, {r.db.Bytes()});
    return true;
}

std::string CsvQuote(std::string_view s) {
    if (s.find_first_of(",\"\r\n") == std::string_view::npos) return std::string(s);
    std::string o = "\"";
    for (char c : s) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}

}  // namespace

// ---- database ----

const Field* Table::Find(std::string_view field) const {
    for (const Field& f : fields)
        if (f.name == field) return &f;
    return nullptr;
}

uint32_t Crc32Mpeg(const uint8_t* data, size_t size) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i << 24;
            for (int k = 0; k < 8; k++) c = (c & 0x80000000u) ? (c << 1) ^ 0x04C11DB7u : c << 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; i++) c = (c << 8) ^ table[((c >> 24) ^ data[i]) & 0xFF];
    return c;
}

uint32_t GetInt(const uint8_t* rec, const Field& f) {
    uint32_t v = 0;
    for (uint32_t i = 0; i < f.bits && i < 32; i++) {
        const uint32_t b = f.bit + i;
        if ((rec[b >> 3] >> (b & 7)) & 1) v |= 1u << i;
    }
    return v;
}

void SetInt(uint8_t* rec, const Field& f, uint32_t value) {
    for (uint32_t i = 0; i < f.bits && i < 32; i++) {
        const uint32_t b = f.bit + i;
        const uint8_t m = uint8_t(1u << (b & 7));
        rec[b >> 3] = ((value >> i) & 1) ? uint8_t(rec[b >> 3] | m) : uint8_t(rec[b >> 3] & ~m);
    }
}

std::string GetString(const uint8_t* rec, const Field& f) {
    const char* p = reinterpret_cast<const char*>(rec + f.bit / 8);
    const size_t n = f.bits / 8;
    return std::string(p, strnlen(p, n));
}

void SetString(uint8_t* rec, const Field& f, std::string_view value) {
    const size_t n = f.bits / 8;
    std::memset(rec + f.bit / 8, 0, n);
    std::memcpy(rec + f.bit / 8, value.data(), std::min(n, value.size()));
}

bool Db::Parse(const uint8_t* bytes, size_t size, std::string& error) {
    bytes_.assign(bytes, bytes + size);
    tables_.clear();
    if (size < kDbHeader || std::memcmp(bytes, kDbMagic, 4) != 0) {
        error = "not a table database";
        return false;
    }
    index_count_ = U32(bytes + 16);
    const size_t index = kDbHeader, first = index + size_t(index_count_) * 8 + 4;
    if (index_count_ == 0 || index_count_ > 256 || first > size) {
        error = "bad table index";
        return false;
    }
    for (uint32_t i = 0; i < index_count_; i++) {
        Table t;
        t.name.assign(reinterpret_cast<const char*>(bytes + index + 8 * i), 4);
        t.pos = first - 4 + U32(bytes + index + 8 * i + 4);
        if (t.pos + kTableHeader > size) {
            error = "table " + t.name + " out of range";
            return false;
        }
        const uint8_t* h = bytes + t.pos;
        t.record_bytes = U32(h + 8), t.capacity = U16(h + 20), t.count = U16(h + 22);
        const uint32_t nfields = h[28];
        t.data = t.pos + kTableHeader + size_t(nfields) * kFieldDef;
        if (U32(h + 4) & kNoRecords) t.capacity = 0;
        t.tail = size_t(h[29]) * kIndexDef;
        if (U32(h + 4) & kMoreData) {
            const size_t next = i + 1 < index_count_ ? first - 4 + U32(bytes + index + 8 * (i + 1) + 4) : size - 4, slots = t.data + size_t(t.capacity) * t.record_bytes;
            if (next < slots + t.tail) t.usable = false;
            else t.tail = next - slots;
        }
        // tables this code cannot place (other kinds of table exist in the game's data) are kept but unusable
        if (t.count > t.capacity || t.End() + 4 > size) t.usable = false;
        for (uint32_t k = 0; t.usable && k < nfields; k++) {
            const uint8_t* d = bytes + t.pos + kTableHeader + k * kFieldDef;
            Field f;
            f.type = U32(d), f.bit = U32(d + 4), f.bits = U32(d + 12);
            f.name.assign(reinterpret_cast<const char*>(d + 8), 4);
            // types 0 (string in the record), 1 (bytes in the record), 2 and 3 (bit fields) are read here; others (13: a string kept
            // outside the record) make the table unusable
            const bool known = f.type < 2 ? (f.bit % 8 == 0 && f.bits % 8 == 0) : (f.type == 2 || f.type == 3) && f.bits <= 32;
            if (!known || f.bit + f.bits > t.record_bytes * 8) t.usable = false;
            t.fields.push_back(f);
        }
        tables_.push_back(std::move(t));
    }
    return true;
}

const Table* Db::Find(std::string_view table) const {
    for (const Table& t : tables_)
        if (t.name == table && t.usable) return &t;
    return nullptr;
}

void Db::SetCount(const Table& t, uint32_t count) { Put16(bytes_.data() + t.pos + 22, uint16_t(count)); }

void Db::RefreshCrcs() {
    uint8_t* b = bytes_.data();
    Put32(b + 20, Crc32Mpeg(b, 20));
    const size_t index_end = kDbHeader + size_t(index_count_) * 8;
    Put32(b + index_end, Crc32Mpeg(b + kDbHeader, index_end - kDbHeader));
    for (const Table& t : tables_) {
        if (!t.usable) continue;  // callers only change databases whose tables are all usable
        Put32(b + t.pos + 36, Crc32Mpeg(b + t.pos + 4, 32));
        Put32(b + t.End(), Crc32Mpeg(b + t.pos + kTableHeader, t.End() - t.pos - kTableHeader));
    }
}

std::vector<size_t> FindDbs(const std::vector<uint8_t>& buf, const std::vector<std::string>& tables) {
    std::vector<size_t> out;
    if (buf.size() < kDbHeader) return out;
    for (size_t i = 0; i + kDbHeader <= buf.size(); i++) {
        if (std::memcmp(buf.data() + i, kDbMagic, 4) != 0) continue;
        if (U32(buf.data() + i + 16) != tables.size() || i + kDbHeader + tables.size() * 8 > buf.size()) continue;
        bool match = true;
        for (size_t k = 0; k < tables.size() && match; k++)
            match = std::memcmp(buf.data() + i + kDbHeader + 8 * k, tables[k].data(), 4) == 0;
        if (match) out.push_back(i);
    }
    return out;
}

// ---- the game's data ----

const char* PositionName(uint32_t pos) { return pos < std::size(kPositions) ? kPositions[pos] : "?"; }

int PositionFromName(std::string_view name) {
    const std::string n = Lower(Trim(name));
    for (size_t i = 0; i < std::size(kPositions); i++)
        if (Lower(kPositions[i]) == n) return int(i);
    return -1;
}

bool LoadDisc(const fs::path& game, DiscData& out, std::string& error) {
    static const char* const kFiles[] = {"TEMPLATE.DAT", "ROSTPS2.DAT", "ICONS.DAT"};
    std::vector<uint8_t>* dst[] = {&out.template_dat, &out.roster_dat, &out.icons_dat};
    std::error_code ec;
    fs::path p = game;
    if (fs::is_regular_file(p, ec) && Lower(U8(p.extension())) != ".iso") p = p.parent_path();  // default.xbe
    if (fs::is_directory(p, ec)) {
        fs::path data = Lower(U8(p.filename())) == "data" ? p : FindCi(p, "Data");
        if (!data.empty() && !FindCi(data, kFiles[0]).empty()) {
            for (int i = 0; i < 3; i++) {
                const fs::path f = FindCi(data, kFiles[i]);
                if (f.empty() || !ReadFile(f, *dst[i])) {
                    error = std::string("missing ") + kFiles[i] + " in " + U8(data);
                    return false;
                }
            }
            return true;
        }
        for (const auto& e : fs::directory_iterator(p, ec))  // a folder holding a disc image, like assets/
            if (e.is_regular_file(ec) && Lower(U8(e.path().extension())) == ".iso") {
                p = e.path();
                break;
            }
    }
    if (!fs::is_regular_file(p, ec)) {
        error = "no game found at " + U8(game) + " (a disc image, or a folder with the game's Data folder)";
        return false;
    }
    kernel::Disc disc;
    if (!disc.Open(p, error)) return false;
    for (int i = 0; i < 3; i++)
        if (!disc.Load(std::string("Data\\") + kFiles[i], *dst[i])) {
            error = std::string("missing Data\\") + kFiles[i] + " on " + U8(p);
            return false;
        }
    return true;
}

bool DefaultPlayers(const DiscData& disc, std::vector<Player>& out, std::string& error) {
    std::vector<Db> teams;
    if (!TeamDbs(disc, teams, error)) return false;
    out.clear();
    for (const Db& db : teams) {
        const Table* t = db.Find("PLAY");
        PlayFields f;
        if (!t || !f.Bind(*t, error)) return false;
        for (uint32_t i = 0; i < t->count; i++) {
            const uint8_t* r = db.Record(*t, i);
            Player p;
            p.team = GetInt(r, *f.team), p.jersey = GetInt(r, *f.jersey), p.position = GetInt(r, *f.pos);
            p.year = GetInt(r, *f.year), p.height = GetInt(r, *f.height), p.weight = GetInt(r, *f.weight) + 160;
            p.first = GetString(r, *f.first), p.last = GetString(r, *f.last);
            out.push_back(std::move(p));
        }
    }
    return true;
}

bool Schools(const DiscData& disc, std::vector<School>& out, std::string& error) {
    out.clear();
    const std::vector<uint8_t>& buf = disc.template_dat;
    for (size_t i = 0; i + kDbHeader <= buf.size(); i++) {
        if (std::memcmp(buf.data() + i, kDbMagic, 4) != 0) continue;
        Db db;
        std::string e;
        if (!ParseAt(buf, i, db, e)) continue;
        const Table* t = db.Find("CTLG");
        if (!t) continue;
        const Field *name = t->Find("TDNA"), *nick = t->Find("TMNA"), *id = t->Find("TLGL");
        if (!name || !nick || !id) continue;
        std::map<uint32_t, School> by_team;
        for (uint32_t r = 0; r < t->count; r++) {
            const uint8_t* rec = db.Record(*t, r);
            School s{GetInt(rec, *id) + 1, GetString(rec, *name), GetString(rec, *nick)};
            by_team.emplace(s.team, s);  // the first entry per team is the current one; later ones are classic teams
        }
        for (auto& [team, s] : by_team) out.push_back(s);
        return true;
    }
    error = "no school list in Data/TEMPLATE.DAT";
    return false;
}

// ---- template and import ----

bool WriteTemplate(const DiscData& disc, std::ostream& csv, std::string& error) {
    std::vector<Player> players;
    std::vector<School> schools;
    if (!DefaultPlayers(disc, players, error) || !Schools(disc, schools, error)) return false;
    std::map<uint32_t, const School*> by_team;
    for (const School& s : schools) by_team[s.team] = &s;
    csv << "team_id,school,nickname,jersey,position,year,height_in,weight_lb,first_name,last_name\r\n";
    for (const Player& p : players) {
        const School* s = by_team.count(p.team) ? by_team[p.team] : nullptr;
        csv << p.team << ',' << CsvQuote(s ? s->name : "") << ',' << CsvQuote(s ? s->nickname : "") << ',' << p.jersey << ','
            << PositionName(p.position) << ',' << (p.year < 4 ? kYears[p.year] : "?") << ',' << p.height << ',' << p.weight
            << ",,\r\n";
    }
    if (!csv) {
        error = "cannot write the template";
        return false;
    }
    return true;
}

namespace {

void PutUtf8(std::string& o, uint32_t c) {
    if (c < 0x80) o += char(c);
    else if (c < 0x800) o += char(0xC0 | c >> 6), o += char(0x80 | (c & 0x3F));
    else if (c < 0x10000) o += char(0xE0 | c >> 12), o += char(0x80 | (c >> 6 & 0x3F)), o += char(0x80 | (c & 0x3F));
    else o += char(0xF0 | c >> 18), o += char(0x80 | (c >> 12 & 0x3F)), o += char(0x80 | (c >> 6 & 0x3F)), o += char(0x80 | (c & 0x3F));
}

// the length of the UTF-8 sequence at i, 0 when it is not one; c is its character
size_t Utf8At(std::string_view s, size_t i, uint32_t& c) {
    const uint8_t b = uint8_t(s[i]);
    const size_t n = b < 0x80 ? 1 : b >= 0xC2 && b < 0xE0 ? 2 : b >= 0xE0 && b < 0xF0 ? 3 : b >= 0xF0 && b < 0xF5 ? 4 : 0;
    if (n == 0 || i + n > s.size()) return 0;
    c = n == 1 ? b : b & (0x7Fu >> n);
    for (size_t k = 1; k < n; k++) {
        if ((uint8_t(s[i + k]) & 0xC0) != 0x80) return 0;
        c = c << 6 | (uint8_t(s[i + k]) & 0x3F);
    }
    return n;
}

// a spreadsheet's text as UTF-8 with \n line ends. Excel saves UTF-8 with a mark, UTF-16 ("Unicode Text"), or, for
// plain "CSV", the PC's own code page, taken here as Windows-1252, which western PCs use.
std::string CsvText(std::string in) {
    std::string s;
    if (in.size() >= 2 && ((in[0] == '\xFF' && in[1] == '\xFE') || (in[0] == '\xFE' && in[1] == '\xFF'))) {
        const size_t lo = in[0] == '\xFF' ? 0 : 1;
        for (size_t i = 2; i + 1 < in.size(); i += 2) {
            const uint32_t c = uint32_t(uint8_t(in[i + lo])) | uint32_t(uint8_t(in[i + 1 - lo])) << 8;
            PutUtf8(s, c >= 0xD800 && c < 0xE000 ? uint32_t('?') : c);  // no name has a character outside the first plane
        }
    } else {
        if (in.compare(0, 3, "\xEF\xBB\xBF") == 0) in.erase(0, 3);
        uint32_t c = 0;
        bool utf8 = true;
        for (size_t i = 0, n = 0; i < in.size() && utf8; i += n) utf8 = (n = Utf8At(in, i, c)) != 0;
        if (utf8) s = std::move(in);
        else
            for (char ch : in) {
                const uint8_t b = uint8_t(ch);
                PutUtf8(s, b == 0x91 || b == 0x92 ? 0x2019u : b == 0x96 || b == 0x97 ? 0x2013u : b == 0x8A || b == 0x9A ? 0x160u
                           : b == 0x8E || b == 0x9E ? 0x17Du : b);
            }
    }
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\r') {
            o += '\n';
            if (i + 1 < s.size() && s[i + 1] == '\n') i++;
        } else o += s[i];
    }
    return o;
}

}  // namespace

// Latin-1 and the few letters beyond it that names in western languages use, without their accents
std::string PlainName(std::string_view name) {
    static const char* const kLatin1[] = {
        "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I", "D", "N", "O", "O", "O", "O",
        "O", nullptr, "O", "U", "U", "U", "U", "Y", "Th", "ss", "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e",
        "e", "i", "i", "i", "i", "d", "n", "o", "o", "o", "o", "o", nullptr, "o", "u", "u", "u", "u", "y", "th", "y"};
    std::string o;
    for (size_t i = 0; i < name.size();) {
        uint32_t c = 0;
        const size_t n = std::max<size_t>(Utf8At(name, i, c), 1);
        const char* plain = nullptr;
        if (c >= 0xC0 && c <= 0xFF) plain = kLatin1[c - 0xC0];
        else if (c == 0x2018 || c == 0x2019 || c == 0x02BB || c == 0x02BC || c == 0xB4 || c == 0x60) plain = "'";
        else if (c >= 0x2010 && c <= 0x2014) plain = "-";
        else if (c == 0xA0) plain = " ";
        else if (c == 0x160) plain = "S";
        else if (c == 0x161) plain = "s";
        else if (c == 0x17D) plain = "Z";
        else if (c == 0x17E) plain = "z";
        if (plain) o += plain;
        else o += name.substr(i, n);
        i += n;
    }
    return Trim(o);
}

std::vector<std::string> SplitCsvLine(std::string_view line, char sep) {
    std::vector<std::string> out(1);
    bool quoted = false;
    for (size_t i = 0; i < line.size(); i++) {
        const char c = line[i];
        if (quoted) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') out.back() += '"', i++;
            else if (c == '"') quoted = false;
            else out.back() += c;
        } else if (c == '"') quoted = true;
        else if (c == sep) out.emplace_back();
        else if (c != '\r' && c != '\n') out.back() += c;
    }
    return out;
}

bool ValidName(std::string_view name, int max, std::string& why) {
    // characters first: an accented letter is two bytes, and "too long" would hide the real problem
    for (size_t i = 0; i < name.size(); i++) {
        const uint8_t c = uint8_t(name[i]);
        if (c < 0x80 && (std::isalnum(c) || c == ' ' || c == '.' || c == '\'' || c == '-')) continue;
        size_t n = 1;  // the whole UTF-8 sequence, so the message shows the character and not one byte of it
        if (c >= 0xC0) n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2;
        why = "has a character the game cannot show ('" + std::string(name.substr(i, n)) + "'); use A-Z, digits, space, . ' -";
        return false;
    }
    if (int(name.size()) > max) {
        why = "longer than " + std::to_string(max) + " letters";
        return false;
    }
    return true;
}

bool BuildRosterSave(const DiscData& disc, std::istream& csv, std::vector<uint8_t>& save, ImportReport& report,
                     std::string& error) {
    report = {};
    EmptyRoster roster;
    if (!roster.Load(disc, error)) return false;
    const Table *trmp = roster.trmp, *dcht = roster.dcht, *play = roster.play;
    const PlayFields& pf = roster.pf;
    std::vector<Db> teams;
    if (!TeamDbs(disc, teams, error)) return false;
    Records players, depth;
    std::vector<uint32_t> team_ids;
    for (const Db& db : teams) {
        const Table *tp = db.Find("PLAY"), *td = db.Find("DCHT");
        if (!tp || !td || tp->record_bytes != play->record_bytes || td->record_bytes != dcht->record_bytes || tp->count == 0) {
            error = "a team roster does not match the template";
            return false;
        }
        team_ids.push_back(GetInt(db.Record(*tp, 0), *pf.team));
        for (uint32_t i = 0; i < tp->count; i++) players.emplace_back(db.Record(*tp, i), db.Record(*tp, i) + tp->record_bytes);
        for (uint32_t i = 0; i < td->count; i++) depth.emplace_back(db.Record(*td, i), db.Record(*td, i) + td->record_bytes);
    }
    if (players.size() > play->capacity || depth.size() > dcht->capacity || team_ids.size() > trmp->capacity) {
        error = "the default roster does not fit the template";
        return false;
    }

    // player lookup: team, jersey, position -> players in disc order (a few keys repeat)
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, std::vector<size_t>> by_key;
    for (size_t i = 0; i < players.size(); i++) {
        const uint8_t* r = players[i].data();
        by_key[{GetInt(r, *pf.team), GetInt(r, *pf.jersey), GetInt(r, *pf.pos)}].push_back(i);
    }
    std::map<std::tuple<uint32_t, uint32_t, uint32_t>, size_t> used;

    // the CSV
    const std::string text = CsvText(std::string(std::istreambuf_iterator<char>(csv), std::istreambuf_iterator<char>()));
    int line_no = 0;
    char sep = ',';
    std::map<std::string, size_t> col;
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        line_no++;
        if (Trim(line).empty()) continue;
        if (col.empty())  // the header says what separates the columns: Excel writes ; where the comma is the decimal point
            for (char c : {';', '\t'})
                if (std::count(line.begin(), line.end(), c) > std::count(line.begin(), line.end(), sep)) sep = c;
        std::vector<std::string> v = SplitCsvLine(line, sep);
        if (col.empty()) {
            for (size_t i = 0; i < v.size(); i++) col[Lower(Trim(v[i]))] = i;
            for (const char* need : {"team_id", "jersey", "position", "first_name", "last_name"})
                if (!col.count(need)) {
                    error = std::string("the CSV header has no ") + need + " column";
                    return false;
                }
            continue;
        }
        auto get = [&](const char* name) { return col[name] < v.size() ? Trim(v[col[name]]) : std::string(); };
        report.rows++;
        const std::string first = PlainName(get("first_name")), last = PlainName(get("last_name"));
        if (first.empty() && last.empty()) continue;
        report.named++;
        const std::string where = "line " + std::to_string(line_no) + ": ";
        uint32_t team = 0, jersey = 0;
        const int pos = PositionFromName(get("position"));
        if (!ParseUint(get("team_id"), team) || !ParseUint(get("jersey"), jersey) || pos < 0) {
            report.problems.push_back(where + "team_id, jersey or position is not valid");
            continue;
        }
        std::string why;
        if (last.empty()) {
            report.problems.push_back(where + "a first name needs a last name");
            continue;
        }
        if (!ValidName(first, kFirstNameMax, why)) {
            report.problems.push_back(where + "first name " + why);
            continue;
        }
        if (!ValidName(last, kLastNameMax, why)) {
            report.problems.push_back(where + "last name " + why);
            continue;
        }
        const auto key = std::make_tuple(team, jersey, uint32_t(pos));
        auto it = by_key.find(key);
        size_t& n = used[key];
        if (it == by_key.end()) {
            report.problems.push_back(where + "no player " + std::to_string(team) + " #" + std::to_string(jersey) + " " +
                                      PositionName(uint32_t(pos)) + " in the game's roster");
            continue;
        }
        if (n >= it->second.size()) {
            report.problems.push_back(where + "more rows than players for team " + std::to_string(team) + " #" +
                                      std::to_string(jersey) + " " + PositionName(uint32_t(pos)));
            continue;
        }
        uint8_t* r = players[it->second[n++]].data();
        SetString(r, *pf.first, first);
        SetString(r, *pf.last, last);
        report.applied++;
    }
    if (col.empty()) {
        error = "the CSV is empty";
        return false;
    }

    return MakeSave(roster, team_ids, depth, players, save);
}

// ---- a roster or a created school from a console's save ----

namespace {

// a database in either byte order. The GameCube's is big-endian: numbers and table and field names are reversed, and
// a bit field counts from the record's most significant bit. Offsets, field positions and checksums are the same.
struct AnyDb {
    struct T {
        std::string name;
        size_t pos = 0, data = 0, end = 0;  // end: the checksum after the records and index definitions
        uint32_t record_bytes = 0, capacity = 0, count = 0;
        bool stored = true, more = false;  // its record slots are in the file; text follows them
        std::vector<Field> fields;
        bool usable = true;  // false for the kinds of table a roster doesn't have, whose records are elsewhere
        size_t Slots() const { return stored ? capacity : 0; }
    };
    const uint8_t* b = nullptr;
    size_t size = 0;
    bool big = false;
    std::vector<T> tables;
    bool sums_ok = false;

    uint32_t N32(size_t at) const { return big ? uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3] : U32(b + at); }
    uint32_t N16(size_t at) const { return big ? uint32_t(b[at]) << 8 | b[at + 1] : U16(b + at); }
    std::string Tag(size_t at) const {
        std::string s(reinterpret_cast<const char*>(b + at), 4);
        if (big) std::reverse(s.begin(), s.end());
        return s;
    }
    // a database at buf[at], every table in bounds; sums_ok says whether its checksums hold
    bool Open(const std::vector<uint8_t>& buf, size_t at) {
        if (at + kDbHeader > buf.size() || std::memcmp(buf.data() + at, kDbMagic, 4) != 0) return false;
        b = buf.data() + at, big = b[4] == 1, size = N32(8);
        const uint32_t count = N32(16);
        const size_t index_end = kDbHeader + size_t(count) * 8;
        if (size > buf.size() - at || count == 0 || count > 256 || index_end + 4 > size) return false;
        sums_ok = N32(20) == Crc32Mpeg(b, 20) && N32(index_end) == Crc32Mpeg(b + kDbHeader, index_end - kDbHeader);
        tables.clear();
        for (uint32_t i = 0; i < count; i++) {
            T t;
            t.name = Tag(kDbHeader + 8 * i);
            t.pos = index_end + N32(kDbHeader + 8 * i + 4);
            if (t.pos + kTableHeader > size) return false;
            t.record_bytes = N32(t.pos + 8), t.capacity = N16(t.pos + 20), t.count = N16(t.pos + 22);
            const uint32_t fields = b[t.pos + 28];
            t.data = t.pos + kTableHeader + size_t(fields) * kFieldDef;
            t.stored = !(N32(t.pos + 4) & kNoRecords), t.more = (N32(t.pos + 4) & kMoreData) != 0;
            const size_t least = t.data + t.Slots() * t.record_bytes + size_t(b[t.pos + 29]) * kIndexDef;
            const size_t end = t.end = !t.more ? least : i + 1 < count ? index_end + N32(kDbHeader + 8 * (i + 1) + 4) : size - 4;
            t.usable = t.count <= t.Slots() && t.record_bytes <= size && least <= end && end + 4 <= size;
            if (!t.usable) {
                tables.push_back(std::move(t));
                continue;
            }
            for (uint32_t k = 0; k < fields; k++) {
                const size_t d = t.pos + kTableHeader + k * kFieldDef;
                t.fields.push_back({Tag(d + 8), N32(d), N32(d + 4), N32(d + 12)});
            }
            sums_ok = sums_ok && N32(t.pos + 36) == Crc32Mpeg(b + t.pos + 4, 32) &&
                      N32(end) == Crc32Mpeg(b + t.pos + kTableHeader, end - t.pos - kTableHeader);
            tables.push_back(std::move(t));
        }
        return true;
    }
    const T* Find(std::string_view name) const {
        for (const T& t : tables)
            if (t.name == name) return &t;
        return nullptr;
    }
    // every record as the game's own table `to` lays it out; false when the two tables differ
    bool Copy(std::string_view name, const Table& to, Records& out) const {
        const T* t = Find(name);
        if (!t || !t->usable || t->record_bytes != to.record_bytes || t->count > to.capacity || t->fields.size() != to.fields.size()) return false;
        for (size_t k = 0; k < to.fields.size(); k++) {
            const Field &x = t->fields[k], &y = to.fields[k];
            if (x.name != y.name || x.type != y.type || x.bit != y.bit || x.bits != y.bits) return false;
        }
        for (uint32_t i = 0; i < t->count; i++) {
            const uint8_t* r = b + t->data + size_t(i) * t->record_bytes;
            if (!big) {
                out.emplace_back(r, r + t->record_bytes);
                continue;
            }
            std::vector<uint8_t> rec(t->record_bytes, 0);
            Little(r, to.fields, rec.data());
            out.push_back(std::move(rec));
        }
        return true;
    }
    // a big-endian record as a little-endian one; the fields are inside it and of the kinds Db::Parse knows
    static void Little(const uint8_t* r, const std::vector<Field>& fields, uint8_t* rec) {
        for (const Field& f : fields) {
            if (f.type < 2) {
                std::memcpy(rec + f.bit / 8, r + f.bit / 8, f.bits / 8);
                continue;
            }
            uint32_t v = 0;
            for (uint32_t k = 0; k < f.bits; k++) v = v << 1 | ((r[(f.bit + k) >> 3] >> (7 - ((f.bit + k) & 7))) & 1);
            SetInt(rec, f, v);
        }
    }
    // the whole database in the Xbox's byte order, its checksums made again. False when a table is of a kind this code
    // doesn't read.
    bool Whole(Db& out, std::string& error) const {
        std::vector<uint8_t> o(b, b + size);
        if (big) {
            std::fill(o.begin() + 4, o.end(), uint8_t(0));
            auto put32 = [&](size_t at) { Put32(o.data() + at, N32(at)); };
            put32(8), put32(16);
            for (size_t i = 0; i < tables.size(); i++) {
                const T& t = tables[i];
                put32(kDbHeader + 8 * i), put32(kDbHeader + 8 * i + 4);
                if (!t.usable || t.more) return false;
                for (size_t at = t.pos + 4; at < t.pos + 20; at += 4) put32(at);
                Put16(o.data() + t.pos + 20, uint16_t(N16(t.pos + 20))), Put16(o.data() + t.pos + 22, uint16_t(t.count));
                o[t.pos + 28] = b[t.pos + 28], o[t.pos + 29] = b[t.pos + 29];
                Put16(o.data() + t.pos + 24, uint16_t(N16(t.pos + 24))), Put16(o.data() + t.pos + 26, uint16_t(N16(t.pos + 26)));
                // an index: its name, two flags (1, 1 in every save seen), its first field and how many
                for (size_t at = t.data + t.Slots() * t.record_bytes; at < t.end; at += kIndexDef) {
                    put32(at), put32(at + 8), put32(at + 12);
                    o[at + 4] = o[at + 5] = 1, o[at + 6] = o[at + 7] = 0;
                }
                for (size_t at = t.pos + kTableHeader; at < t.data; at += 4) put32(at);
                for (const Field& f : t.fields)
                    if ((f.type != 0 && f.type != 1 && f.type != 2 && f.type != 3) || (f.type < 2 && (f.bit % 8 || f.bits % 8)) ||
                        (f.type >= 2 && f.bits > 32) || uint64_t(f.bit) + f.bits > uint64_t(t.record_bytes) * 8)
                        return false;
                for (uint32_t r = 0; r < t.count; r++) {
                    const size_t at = t.data + size_t(r) * t.record_bytes;
                    Little(b + at, t.fields, o.data() + at);
                }
            }
        }
        if (!out.Parse(o.data(), o.size(), error)) return false;
        for (const Table& t : out.Tables())
            if (!t.usable) return false;
        out.RefreshCrcs();
        return true;
    }
};

// what a save without a roster is, for the player who picked the wrong file; "" when there is nothing to say
std::string WhatElse(const SaveBlob& s) {
    // the PS2's folder name: BASLUS-20719, a letter for the kind of save, its name. The file's own bytes first: a .psv
    // file's name has the part after the number in hexadecimal.
    std::string head(s.bytes.begin(), s.bytes.begin() + ptrdiff_t(std::min<size_t>(s.bytes.size(), 0x400)));
    head += '\n' + s.name;
    if (const size_t at = head.find("BASLUS-"); at != std::string::npos && at + 13 <= head.size()) {
        if (head.compare(at + 7, 5, "20719") != 0) return "a save from another PS2 game";
        if (head[at + 12] == 'L') return "a draft class, which this game makes for Madden NFL 2004 to read";
    }
    AnyDb db;
    for (size_t i = 0; i + kDbHeader <= s.bytes.size(); i++) {
        if (std::memcmp(s.bytes.data() + i, kDbMagic, 4) != 0 || !db.Open(s.bytes, i)) continue;
        if (db.Find("GOPT") && db.Find("SOPT")) return "a settings save";
    }
    return "";
}

}  // namespace

bool IsSheet(const fs::path& file) {
    const std::string ext = Lower(U8(file.extension()));
    return ext == ".csv" || ext == ".txt" || ext == ".tsv";
}

namespace {

// A name in the game's letters: a stray byte is dropped, the font has nothing for it. True when something was.
bool CleanName(uint8_t* record, const Field& f) {
    const std::string name = GetString(record, f);
    std::string ok;
    for (char c : name)
        if (uint8_t(c) >= 0x20 && uint8_t(c) < 0x7F) ok += c;
    if (ok == name) return false;
    SetString(record, f, ok);
    return true;
}

bool SchoolSave(const AnyDb& from, SaveFile& save, ConsoleReport& report, std::string& error);
bool IsDynasty(const AnyDb& db) { return db.Find("COCH") && db.Find("DCHT") && db.Find("TEAM") && db.Find("SCHD"); }
bool DynastySave(const DiscData& disc, const AnyDb& from, const SaveBlob& blob, SaveFile& save, ConsoleReport& report, std::string& error);

}  // namespace

bool BuildFromConsole(const DiscData& disc, const std::vector<uint8_t>& file, SaveFile& out, ConsoleReport& report,
                      std::string& error) {
    out = {};
    std::vector<uint8_t>& save = out.bytes;
    report = {};
    std::vector<SaveBlob> blobs;
    if (!Unpack(file, blobs, error)) return false;
    AnyDb db;
    const SaveBlob* from = nullptr;
    for (const SaveBlob& s : blobs)
        for (size_t i = 0; i + kDbHeader <= s.bytes.size(); i++) {
            if (std::memcmp(s.bytes.data() + i, kDbMagic, 4) != 0) continue;
            AnyDb d;
            if (!d.Open(s.bytes, i)) continue;
            const bool is_roster = d.tables.size() == 3 && d.Find("TRMP") && d.Find("DCHT") && d.Find("PLAY");
            if (!is_roster && !d.Find("CTTB") && !IsDynasty(d)) continue;
            if (++report.saves == 1) db = std::move(d), from = &s;
        }
    if (!from) {
        std::string what;
        for (const SaveBlob& s : blobs)
            if (what = WhatElse(s); !what.empty()) break;
        error = what.empty() ? "no NCAA Football 2004 roster, created school or Dynasty in this file"
                             : "this is " + what + ", not a roster, a created school or a Dynasty";
        return false;
    }
    if (!db.sums_ok) {
        error = "the save in this file is damaged (its checksums don't match)";
        return false;
    }
    report.name = from->name;
    // an Xbox save has its database right after its name and signature; in the PS2's packed files that place is inside
    // their own headers
    const size_t at = size_t(db.b - from->bytes.data());
    report.console = db.big ? "GameCube" : at == kSaveDbAt ? "Xbox" : "PlayStation 2";
    if (db.Find("CTTB")) return SchoolSave(db, out, report, error);
    if (IsDynasty(db)) return DynastySave(disc, db, *from, out, report, error);

    EmptyRoster roster;
    if (!roster.Load(disc, error)) return false;
    Records teams, depth, players;
    if (!db.Copy("TRMP", *roster.trmp, teams) || !db.Copy("DCHT", *roster.dcht, depth) || !db.Copy("PLAY", *roster.play, players)) {
        error = "this roster is laid out differently: it is from another game or another year";
        return false;
    }

    // The game trusts a roster it loads, so one that doesn't hold together is refused here. All rosters seen, edited
    // ones included, pass these.
    std::vector<Player> stock;
    if (!DefaultPlayers(disc, stock, error)) return false;
    std::set<uint32_t> known;
    for (const Player& p : stock) known.insert(p.team);
    std::vector<uint32_t> team_ids;
    for (const auto& r : teams) team_ids.push_back(GetInt(r.data(), *roster.trmp_team));
    const Field *id = roster.play->Find("PGID"), *d_id = roster.dcht->Find("PGID"), *d_team = roster.dcht->Find("TGID");
    if (!id || !d_id || !d_team) {
        error = "the player table lacks a field this tool needs";
        return false;
    }
    if (std::set<uint32_t>(team_ids.begin(), team_ids.end()) != known || team_ids.size() != known.size()) {
        error = "this roster's teams are not this game's";
        return false;
    }
    const PlayFields& pf = roster.pf;
    std::map<uint32_t, uint32_t> team_of;
    for (auto& r : players) {
        const uint32_t team = GetInt(r.data(), *pf.team);
        if (!known.count(team) || GetInt(r.data(), *pf.pos) >= std::size(kPositions) ||
            !team_of.emplace(GetInt(r.data(), *id), team).second) {
            error = "this roster has players that don't fit the game (a wrong team or position, or one listed twice)";
            return false;
        }
        const bool first = CleanName(r.data(), *pf.first), last = CleanName(r.data(), *pf.last);
        report.cleaned += first || last;
        report.players++;
        report.named += !GetString(r.data(), *pf.first).empty();
    }
    for (uint32_t t : known)
        if (std::none_of(team_of.begin(), team_of.end(), [&](const auto& p) { return p.second == t; })) {
            error = "this roster has a team without players";
            return false;
        }
    for (const auto& r : depth)
        if (auto it = team_of.find(GetInt(r.data(), *d_id)); it == team_of.end() || it->second != GetInt(r.data(), *d_team)) {
            error = "this roster's depth charts name players who are not on the team";
            return false;
        }
    return MakeSave(roster, team_ids, depth, players, save);
}

namespace {

// A created school: the team, its color palette, players, depth chart, stadium and uniforms. The save's own database is
// kept whole. The disc has no empty one to compare with, so its tables are known by their size and the checksum of
// their field definitions, the same on all three consoles.
bool SchoolSave(const AnyDb& from, SaveFile& save, ConsoleReport& report, std::string& error) {
    struct Known {
        const char* name;
        uint32_t record_bytes, capacity, fields;
    };
    static constexpr Known kTables[] = {{"CTTB", 256, 1, 0xC33D3F9A}, {"CTPL", 260, 1, 0x6C96A972}, {"CTPT", 60, 55, 0x716AAE73},
                                        {"CTDC", 4, 88, 0x4A436AFB},  {"CTST", 148, 1, 0x10E9ED73}, {"CTUN", 80, 4, 0x7313AE7B}};
    Db db;
    bool same = from.tables.size() == std::size(kTables) && from.Whole(db, error);
    for (size_t i = 0; same && i < std::size(kTables); i++) {
        const Table& t = db.Tables()[i];
        same = t.name == kTables[i].name && t.record_bytes == kTables[i].record_bytes && t.capacity == kTables[i].capacity &&
               Crc32Mpeg(db.Bytes().data() + t.pos + kTableHeader, t.data - t.pos - kTableHeader) == kTables[i].fields;
    }
    if (!same) {
        error = "this created school is laid out differently: it is from another game or another year";
        return false;
    }
    // the palette (CTPL's 64 colors) is the one thing the GameCube version keeps in another byte order than its numbers
    if (from.big) {
        uint8_t* r = db.Record(db.Tables()[1], 0);
        for (const Field& f : db.Tables()[1].fields)
            if (f.bits == 32) {
                const uint32_t v = GetInt(r, f);
                SetInt(r, f, v >> 24 | (v >> 8 & 0xFF00) | (v << 8 & 0xFF0000) | v << 24);
            }
    }
    // the same trust as with a roster: what the game is given has to hold together
    const Table &team = db.Tables()[0], &players = db.Tables()[2], &depth = db.Tables()[3];
    const char* const wrong = "this created school doesn't hold together (its players, depth chart or uniforms are not its own)";
    if (team.count != 1 || db.Tables()[1].count != 1 || db.Tables()[4].count != 1 || db.Tables()[5].count != 4 || players.count == 0) {
        error = wrong;
        return false;
    }
    uint8_t* t = db.Record(team, 0);
    const uint32_t id = GetInt(t, *team.Find("TGID"));
    std::set<uint32_t> ids;
    const Field &p_id = *players.Find("PGID"), &p_team = *players.Find("TGID"), &p_pos = *players.Find("PPOS"),
                &first = *players.Find("PFNA"), &last = *players.Find("PLNA");
    for (uint32_t i = 0; i < players.count; i++) {
        uint8_t* r = db.Record(players, i);
        if (GetInt(r, p_team) != id || GetInt(r, p_pos) >= std::size(kPositions) || !ids.insert(GetInt(r, p_id)).second) {
            error = wrong;
            return false;
        }
        const bool a = CleanName(r, first), c = CleanName(r, last);
        report.cleaned += a || c;
        report.players++;
        report.named += !GetString(r, first).empty();
    }
    for (uint32_t i = 0; i < depth.count; i++) {
        const uint8_t* r = db.Record(depth, i);
        if (GetInt(r, *depth.Find("TGID")) != id || !ids.count(GetInt(r, *depth.Find("PGID")))) {
            error = wrong;
            return false;
        }
    }
    for (const char* f : {"TDNA", "TMNA", "TSNA"}) CleanName(t, *team.Find(f));
    report.school = Trim(GetString(t, *team.Find("TDNA")) + " " + GetString(t, *team.Find("TMNA")));
    // the game names the save after the school's short name, which is also the file's name here
    save.kind = "CrSchl", save.icon = 0;
    save.name = Trim(GetString(t, *team.Find("TSNA")));
    if (save.name.empty() || save.name.find_first_of("\\/:*?\"<>|") != std::string::npos || save.name.back() == '.') {
        error = "this created school's short name can't be a file's name";
        return false;
    }
    db.RefreshCrcs();
    save.bytes = WrapSave(save.name, {db.Bytes()});
    return true;
}

// whether two databases have the same tables with the same fields
bool SameLayout(const AnyDb& x, const AnyDb& y) {
    bool same = x.tables.size() == y.tables.size();
    for (size_t i = 0; same && i < x.tables.size(); i++) {
        const AnyDb::T &a = x.tables[i], &b = y.tables[i];
        same = a.usable && a.name == b.name && a.record_bytes == b.record_bytes && a.capacity == b.capacity && a.fields.size() == b.fields.size();
        for (size_t k = 0; same && k < a.fields.size(); k++)
            same = a.fields[k].name == b.fields[k].name && a.fields[k].type == b.fields[k].type && a.fields[k].bit == b.fields[k].bit &&
                   a.fields[k].bits == b.fields[k].bits;
    }
    return same;
}

// a Dynasty: one database with everything in it, and during the off-season a second one with the recruiting. Both are
// compared with the empty ones on the disc. What their tables say isn't checked: a Dynasty is saved at any point of its
// year, when players without a team and the like are normal.
constexpr size_t kDynastySize = 0x278000;  // every Dynasty's file, whatever the size of its databases
bool DynastySave(const DiscData& disc, const AnyDb& from, const SaveBlob& blob, SaveFile& save, ConsoleReport& report, std::string& error) {
    // the second follows the first, on the Xbox after its signature
    AnyDb recruiting;
    const size_t end = size_t(from.b - blob.bytes.data()) + from.size, next = report.console == "Xbox" ? end + 20 : end;
    const bool two = next + kDbHeader <= blob.bytes.size() && std::memcmp(blob.bytes.data() + next, kDbMagic, 4) == 0;
    if (two && (!recruiting.Open(blob.bytes, next) || !recruiting.sums_ok)) {
        error = "the save in this file is damaged (its recruiting data is incomplete)";
        return false;
    }
    bool found = false, same = false, same_recruiting = !two;
    for (size_t i = 0; i + kDbHeader <= disc.template_dat.size(); i++) {
        AnyDb empty;
        if (std::memcmp(disc.template_dat.data() + i, kDbMagic, 4) != 0 || !empty.Open(disc.template_dat, i)) continue;
        if (!found && IsDynasty(empty)) found = true, same = SameLayout(from, empty);
        same_recruiting = same_recruiting || SameLayout(recruiting, empty);
    }
    if (!found) {
        error = "no empty Dynasty in Data/TEMPLATE.DAT";
        return false;
    }
    std::vector<std::vector<uint8_t>> dbs;
    size_t size = kSaveDbAt + 20;
    for (const AnyDb* d : {&from, static_cast<const AnyDb*>(&recruiting)}) {
        if (!same || !same_recruiting || !d->b) continue;
        Db db;
        if (d->big && !d->Whole(db, error)) same = false;
        dbs.push_back(d->big ? db.Bytes() : std::vector<uint8_t>(d->b, d->b + d->size));
        size += dbs.back().size() + 20;
    }
    if (!same || !same_recruiting || size > kDynastySize) {
        error = "this Dynasty is laid out differently: it is from another game or another year";
        return false;
    }
    if (const AnyDb::T* players = from.Find("PLAY")) report.players = int(players->count);
    report.dynasty = true;
    save.kind = "Dyn", save.icon = 1, save.name = "Dyn1";
    if (report.console == "Xbox") {  // the name it was saved under, where it can be a file's name
        const char* p = reinterpret_cast<const char*>(blob.bytes.data());
        const std::string name(p, strnlen(p, kSaveSigAt - 1));
        if (!name.empty() && std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(uint8_t(c)); })) save.name = name;
    }
    save.bytes = WrapSave(save.name, dbs, kDynastySize);
    return true;
}

}  // namespace

namespace {

// copies a save folder to <backup_dir>/<local time>/ when it holds the save
bool BackUp(const fs::path& dir, const std::string& file, const fs::path& backup_dir, fs::path& backed_up, std::string& error) {
    std::error_code ec;
    if (backup_dir.empty() || !fs::exists(dir / file, ec)) return true;
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    backed_up = backup_dir / stamp;
    for (int n = 2; fs::exists(backed_up, ec) && n < 1000; n++) backed_up = backup_dir / (std::string(stamp) + "-" + std::to_string(n));
    fs::create_directories(backed_up, ec);
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        if (ec) break;
        fs::copy_file(e.path(), backed_up / e.path().filename(), fs::copy_options::overwrite_existing, ec);
        if (ec) break;
    }
    if (ec) {
        error = "cannot back up the current save to " + U8(backed_up) + ": " + ec.message();
        return false;
    }
    return true;
}

}  // namespace

bool HasRosterSave(const fs::path& title_dir) {
    std::error_code ec;
    return fs::exists(title_dir / kSaveFolder / kSaveFile, ec);
}

bool RemoveRosterSave(const fs::path& title_dir, const fs::path& backup_dir, fs::path& backed_up, std::string& error) {
    backed_up.clear();
    const fs::path dir = title_dir / kSaveFolder;
    if (!BackUp(dir, kSaveFile, backup_dir, backed_up, error)) return false;
    std::error_code ec;
    fs::remove_all(dir, ec);
    if (ec) {
        error = "cannot remove " + U8(dir) + ": " + ec.message();
        return false;
    }
    return true;
}

bool InstallRosterSave(const DiscData& disc, const std::vector<uint8_t>& save, const fs::path& title_dir,
                       const fs::path& backup_dir, fs::path& backed_up, std::string& error) {
    SaveFile s;
    s.bytes = save;
    return InstallSave(disc, s, title_dir, backup_dir, backed_up, error);
}

std::string SaveFolder(std::string_view file) {
    uint64_t h = 0;
    for (char c : file) h = (h * 0x10000 + uint8_t(c)) % 0xFFFFFFFFFFC5ull;  // each step stays below 2^64
    std::string s(12, '0');
    for (size_t i = 12; i-- > 0; h >>= 4) s[i] = "0123456789ABCDEF"[h & 15];
    return s;
}

void Rename(SaveFile& save, const std::string& name) {
    std::vector<uint8_t>& b = save.bytes;
    std::memset(b.data(), 0, kSaveSigAt);
    std::memcpy(b.data(), name.data(), std::min(name.size(), kSaveSigAt - 1));
    Sign(reinterpret_cast<const uint8_t*>(name.data()), name.size(), b.data() + kSaveSigAt);
    save.name = name;
}

std::string FreeName(const SaveFile& save, const std::string& base, const fs::path& title_dir) {
    // free, or taken by this same save: everything after the name and its signature is equal
    auto fits = [&](const std::string& name) {
        const std::string file = save.kind + "-" + name;
        const fs::path p = title_dir / SaveFolder(file) / file;
        std::error_code ec;
        if (!fs::exists(p, ec)) return true;
        std::vector<uint8_t> there;
        return ReadFile(p, there) && there.size() == save.bytes.size() &&
               std::equal(there.begin() + kSaveDbAt, there.end(), save.bytes.begin() + kSaveDbAt);
    };
    if (fits(save.name)) return save.name;
    for (int n = 1; n < 1000; n++)
        if (const std::string name = base + std::to_string(n); fits(name)) return name;
    return save.name;
}

bool InstallSave(const DiscData& disc, const SaveFile& save, const fs::path& title_dir, const fs::path& backup_dir,
                 fs::path& backed_up, std::string& error) {
    backed_up.clear();
    std::vector<uint8_t> icon;
    if (!TerfEntry(disc.icons_dat, save.icon, icon) || icon.size() < 4 || std::memcmp(icon.data(), "XPR0", 4) != 0) {
        error = "no icon for the save in Data/ICONS.DAT";
        return false;
    }
    std::error_code ec;
    const std::string file = save.kind + "-" + save.name;
    const fs::path dir = title_dir / SaveFolder(file);
    if (!BackUp(dir, file, backup_dir, backed_up, error)) return false;
    fs::create_directories(dir, ec);
    if (ec) {
        error = "cannot create " + U8(dir) + ": " + ec.message();
        return false;
    }
    // SaveMeta.xbx: UTF-16LE with a byte order mark, "Name=<file>" and CRLF, as the game writes it
    std::vector<uint8_t> meta = {0xFF, 0xFE};
    for (char c : "Name=" + file + "\r\n") meta.push_back(uint8_t(c)), meta.push_back(0);
    return WriteFileAtomic(dir / "saveimage.xbx", icon.data(), icon.size(), error) &&
           WriteFileAtomic(dir / "SaveMeta.xbx", meta.data(), meta.size(), error) &&
           WriteFileAtomic(dir / file, save.bytes.data(), save.bytes.size(), error);
}

}  // namespace roster
