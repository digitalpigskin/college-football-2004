// Tests for src/roster on synthetic databases (no game data): CRCs, bit fields, CSV, the template, the import, rosters
// from console saves in their containers, damaged files, and the installed save. Built and run by CI's host-tools jobs.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include "kernel/crypto.h"
#include "roster/roster.h"
#include "roster/unpack.h"

namespace fs = std::filesystem;
using roster::Field;

namespace {

int g_failed = 0;
#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            g_failed++;                                                  \
        }                                                                \
    } while (0)

void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v) { for (int i = 0; i < 4; i++) b[at + i] = uint8_t(v >> (8 * i)); }
uint32_t U32(const std::vector<uint8_t>& b, size_t at) { return b[at] | b[at + 1] << 8 | b[at + 2] << 16 | uint32_t(b[at + 3]) << 24; }

struct TableSpec {
    std::string name;
    uint32_t record_bytes, capacity;
    std::vector<Field> fields;
    std::vector<std::vector<uint8_t>> records;
    uint32_t indexes = 0;  // index definitions after the slots
    bool stored = true;    // false: the slots are not in the file
    uint32_t extra = 0;    // bytes of text after everything else
    size_t Size() const { return 40 + 16 * fields.size() + (stored ? size_t(capacity) * record_bytes : 0) + 16 * indexes + extra; }
};

// a DB block in the game's layout (docs/roster-format.md), CRCs filled in
std::vector<uint8_t> MakeDb(const std::vector<TableSpec>& tables) {
    const size_t index_end = 24 + 8 * tables.size();
    std::vector<size_t> pos;
    size_t at = index_end;
    for (const auto& t : tables) {
        pos.push_back(at);
        at += t.Size();
    }
    std::vector<uint8_t> b(at + 4, 0);
    std::memcpy(b.data(), "DB\0\x08", 4);
    Put32(b, 8, uint32_t(b.size()));
    Put32(b, 16, uint32_t(tables.size()));
    for (size_t i = 0; i < tables.size(); i++) {
        std::memcpy(b.data() + 24 + 8 * i, tables[i].name.data(), 4);
        Put32(b, 24 + 8 * i + 4, uint32_t(pos[i] - index_end));
        const auto& t = tables[i];
        const size_t p = pos[i];
        Put32(b, p + 4, t.extra ? 0x46 : !t.stored ? 0x1A : t.name == "RCPT" ? 0xE : 2);
        b[p + 29] = uint8_t(t.indexes);
        Put32(b, p + 8, t.record_bytes);
        Put32(b, p + 12, t.record_bytes * 8 - 1);
        b[p + 20] = uint8_t(t.capacity), b[p + 21] = uint8_t(t.capacity >> 8);
        b[p + 22] = uint8_t(t.records.size()), b[p + 23] = uint8_t(t.records.size() >> 8);
        b[p + 28] = uint8_t(t.fields.size());
        for (size_t k = 0; k < t.fields.size(); k++) {
            const size_t d = p + 40 + 16 * k;
            Put32(b, d, t.fields[k].type);
            Put32(b, d + 4, t.fields[k].bit);
            std::memcpy(b.data() + d + 8, t.fields[k].name.data(), 4);
            Put32(b, d + 12, t.fields[k].bits);
        }
        const size_t data = p + 40 + 16 * t.fields.size();
        for (size_t r = 0; r < t.records.size(); r++) std::memcpy(b.data() + data + r * t.record_bytes, t.records[r].data(), t.record_bytes);
        for (size_t k = 0; k < t.extra; k++) b[p + t.Size() - t.extra + k] = uint8_t(k + 1);
        for (size_t k = 0, x = p + t.Size() - t.extra - 16 * t.indexes; k < t.indexes; k++, x += 16)
            std::memcpy(b.data() + x, "TEST\1\1", 6), Put32(b, x + 8, uint32_t(k)), Put32(b, x + 12, 1);
    }
    roster::Db db;
    std::string error;
    if (!db.Parse(b.data(), b.size(), error)) {
        std::fprintf(stderr, "MakeDb: %s\n", error.c_str());
        std::abort();
    }
    db.RefreshCrcs();
    return db.Bytes();
}

// the player table's fields at the game's positions
const std::vector<Field> kPlay = {{"PFNA", 0, 0, 80},   {"PLNA", 0, 80, 104}, {"PWGT", 3, 192, 8}, {"TGID", 3, 250, 9},
                                  {"PJEN", 3, 347, 7},  {"PYER", 3, 405, 3},  {"PPOS", 3, 440, 5}, {"PHGT", 3, 453, 7}};
const std::vector<Field> kDcht = {{"PGID", 3, 0, 14}, {"TGID", 3, 14, 9}, {"PPOS", 3, 23, 5}, {"ddep", 3, 28, 3}};
const std::vector<Field> kTrmp = {{"TGID", 3, 0, 9}, {"TRID", 3, 9, 9}};
const std::vector<Field> kCtlg = {{"TDNA", 0, 0, 168}, {"TMNA", 0, 168, 144}, {"TLGL", 3, 312, 16}};

std::vector<uint8_t> Player(uint32_t team, uint32_t jersey, uint32_t pos, const char* last) {
    std::vector<uint8_t> r(60, 0);
    roster::SetString(r.data(), kPlay[1], last);
    roster::SetInt(r.data(), kPlay[2], 40);  // 200 lb
    roster::SetInt(r.data(), kPlay[3], team);
    roster::SetInt(r.data(), kPlay[4], jersey);
    roster::SetInt(r.data(), kPlay[5], 2);
    roster::SetInt(r.data(), kPlay[6], pos);
    roster::SetInt(r.data(), kPlay[7], 74);
    return r;
}

std::vector<uint8_t> School(uint32_t id, const char* name, const char* nick) {
    std::vector<uint8_t> r(41, 0);
    roster::SetString(r.data(), kCtlg[0], name);
    roster::SetString(r.data(), kCtlg[1], nick);
    roster::SetInt(r.data(), kCtlg[2], id);
    return r;
}

// a made-up disc: two teams (ids 1 and 143, the gap as on the real disc), one repeated player key
roster::DiscData MakeDisc() {
    roster::DiscData d;
    std::vector<uint8_t> junk(100, 0x55);
    d.template_dat = junk;
    for (auto& part : {MakeDb({{"CTFS", 4, 1, {{"TLGL", 3, 0, 16}}, {}},
                               {"CTLG", 41, 4, kCtlg, {School(0, "Testville", "Testers"), School(142, "Example State", "Samples"),
                                                       School(0, "1950 Testville", "Testers")}}}),
                       MakeDb({{"TRMP", 4, 4, kTrmp, {}}, {"DCHT", 4, 16, kDcht, {}}, {"PLAY", 60, 8, kPlay, {}}})})
        d.template_dat.insert(d.template_dat.end(), part.begin(), part.end()), d.template_dat.insert(d.template_dat.end(), 7, 0);
    d.roster_dat = junk;
    auto dc = [](uint32_t pg, uint32_t team) {
        std::vector<uint8_t> r(4, 0);
        roster::SetInt(r.data(), kDcht[0], pg), roster::SetInt(r.data(), kDcht[1], team);
        return r;
    };
    for (auto& part : {MakeDb({{"PLAY", 60, 4, kPlay, {Player(1, 16, 0, "QB #16"), Player(1, 4, 17, "FS #4"), Player(1, 4, 3, "WR #4")}},
                               {"DCHT", 4, 4, kDcht, {dc(1, 1), dc(2, 1)}}}),
                       MakeDb({{"PLAY", 60, 4, kPlay, {Player(143, 7, 16, "CB #7"), Player(143, 7, 16, "CB #7")}},
                               {"DCHT", 4, 4, kDcht, {dc(3, 143)}}})})
        d.roster_dat.insert(d.roster_dat.end(), part.begin(), part.end());
    // ICONS.DAT: TERF, header 0x40, DIR1 of 0x40 bytes, four 8-byte icons; entry 3 is the roster's
    d.icons_dat.assign(0x80 + 4 * 8, 0);
    std::memcpy(d.icons_dat.data(), "TERF", 4);
    Put32(d.icons_dat, 4, 0x40);
    std::memcpy(d.icons_dat.data() + 0x40, "DIR1", 4);
    Put32(d.icons_dat, 0x44, 0x40);
    for (uint32_t i = 0; i < 4; i++) {
        Put32(d.icons_dat, 0x48 + 8 * i, 8 * i);
        Put32(d.icons_dat, 0x4C + 8 * i, 8);
        std::memcpy(d.icons_dat.data() + 0x80 + 8 * i, "XPR0", 4);
        d.icons_dat[0x80 + 8 * i + 4] = uint8_t('0' + i);
    }
    return d;
}

void TestCrc() {
    const char* s = "123456789";
    CHECK(roster::Crc32Mpeg(reinterpret_cast<const uint8_t*>(s), 9) == 0x0376E6E7u);  // CRC-32/MPEG-2 check value
}

void TestBits() {
    std::vector<uint8_t> r(8, 0xFF);
    Field f{"X", 3, 13, 9};
    roster::SetInt(r.data(), f, 0x155);
    CHECK(roster::GetInt(r.data(), f) == 0x155);
    CHECK(r[0] == 0xFF && (r[1] & 0x1F) == 0x1F && (r[2] >> 6) == 0x3);  // neighbours untouched
    Field s{"S", 0, 8, 32};
    roster::SetString(r.data(), s, "ABCDEFG");
    CHECK(roster::GetString(r.data(), s) == "ABCD");
    roster::SetString(r.data(), s, "Z");
    CHECK(roster::GetString(r.data(), s) == "Z" && r[2] == 0 && r[4] == 0);
}

void TestDb() {
    std::vector<uint8_t> b = MakeDb({{"TEST", 8, 3, {{"NUMB", 3, 0, 9}, {"NAME", 0, 16, 32}}, {std::vector<uint8_t>(8, 1)}}});
    roster::Db db;
    std::string error;
    CHECK(db.Parse(b.data(), b.size(), error));
    const roster::Table* t = db.Find("TEST");
    CHECK(t && t->count == 1 && t->capacity == 3 && t->record_bytes == 8 && t->Find("NAME"));
    // every CRC where docs/roster-format.md puts it
    CHECK(U32(b, 20) == roster::Crc32Mpeg(b.data(), 20));
    CHECK(U32(b, 32) == roster::Crc32Mpeg(b.data() + 24, 8));
    CHECK(U32(b, 32 + 36) == roster::Crc32Mpeg(b.data() + 36, 32));
    CHECK(U32(b, t->End()) == roster::Crc32Mpeg(b.data() + 32 + 40, t->End() - 72));
    // a refresh of a correct block changes nothing
    db.RefreshCrcs();
    CHECK(db.Bytes() == b);
    // found inside other bytes, and not mistaken for a block with other tables
    std::vector<uint8_t> buf(13, 0);
    buf.insert(buf.end(), b.begin(), b.end());
    CHECK(roster::FindDbs(buf, {"TEST"}) == std::vector<size_t>{13});
    CHECK(roster::FindDbs(buf, {"PLAY"}).empty());
    CHECK(!db.Parse(b.data(), 10, error));
    // a table with a field kind this code does not read parses, but is not offered
    std::vector<uint8_t> other = MakeDb({{"GOOD", 4, 1, {{"NUMB", 3, 0, 8}}, {}}, {"ODDS", 4, 1, {{"TEXT", 13, 0, 80}}, {}}});
    CHECK(db.Parse(other.data(), other.size(), error) && db.Find("GOOD") && !db.Find("ODDS") && db.Tables().size() == 2);
}

void TestCsv() {
    auto v = roster::SplitCsvLine("1,\"Smith, Jr\",\"say \"\"hi\"\"\",,x\r");
    CHECK(v.size() == 5 && v[1] == "Smith, Jr" && v[2] == "say \"hi\"" && v[3].empty() && v[4] == "x");
    std::string why;
    CHECK(roster::ValidName("D'Andrea", 12, why) && roster::ValidName("St. John-Smith", 14, why) && roster::ValidName("", 10, why));
    CHECK(!roster::ValidName("Abcdefghijk", 10, why));
    CHECK(!roster::ValidName("Jos\xC3\xA9", 10, why) && !roster::ValidName("a,b", 10, why));
    CHECK(!roster::ValidName("Ren\xC3\xA9" "eeeeee", 10, why) && why.find("'\xC3\xA9'") != std::string::npos);
    CHECK(roster::PositionFromName(" qb ") == 0 && roster::PositionFromName("ROLB") == 15 && roster::PositionFromName("XX") == -1);
}

void TestImport() {
    const roster::DiscData disc = MakeDisc();
    std::vector<roster::Player> players;
    std::vector<roster::School> schools;
    std::string error;
    CHECK(roster::DefaultPlayers(disc, players, error) && players.size() == 5);
    CHECK(roster::Schools(disc, schools, error) && schools.size() == 2 && schools[0].name == "Testville" && schools[1].team == 143);

    std::ostringstream tmpl;
    CHECK(roster::WriteTemplate(disc, tmpl, error));
    const std::string t = tmpl.str();
    CHECK(t.find("team_id,school,nickname,jersey,position,year,height_in,weight_lb,first_name,last_name\r\n") == 0);
    CHECK(t.find("1,Testville,Testers,16,QB,JR,74,200,,\r\n") != std::string::npos);
    CHECK(t.find("143,Example State,Samples,7,CB,JR,74,200,,\r\n") != std::string::npos);

    // a filled template, Excel style: BOM, quotes, CRLF, columns reordered, problems mixed in
    std::istringstream csv(
        "\xEF\xBB\xBF" "last_name,first_name,position,jersey,team_id\r\n"
        "Quarterback,Alex,QB,16,1\r\n"
        "Safety,Blake,FS,4,1\r\n"
        "\"O'Receiver\",Casey,wr,4,1\r\n"
        "One,Dana,CB,7,143\r\n"
        "Two,Eli,CB,7,143\r\n"
        "Three,Fay,CB,7,143\r\n"
        "Nobody,Gus,QB,99,1\r\n"
        "Waytoolongname,Hal,QB,16,1\r\n"
        ",,QB,16,1\r\n");
    std::vector<uint8_t> save;
    roster::ImportReport rep;
    CHECK(roster::BuildRosterSave(disc, csv, save, rep, error));
    CHECK(rep.rows == 9 && rep.named == 8 && rep.applied == 5 && rep.problems.size() == 3);
    CHECK(save.size() == 0x4000 && std::memcmp(save.data(), "Rost1", 5) == 0);

    // the save's DB: names applied, repeated keys in order, teams listed with their real ids, CRCs and digests valid
    roster::Db db;
    const uint32_t size = U32(save, 0x25 + 8);
    CHECK(db.Parse(save.data() + 0x25, size, error));
    const roster::Table *play = db.Find("PLAY"), *trmp = db.Find("TRMP"), *dcht = db.Find("DCHT");
    CHECK(play && play->count == 5 && trmp && trmp->count == 2 && dcht && dcht->count == 3);
    auto name = [&](uint32_t i) {
        return roster::GetString(db.Record(*play, i), *play->Find("PFNA")) + " " + roster::GetString(db.Record(*play, i), *play->Find("PLNA"));
    };
    CHECK(name(0) == "Alex Quarterback" && name(1) == "Blake Safety" && name(2) == "Casey O'Receiver");
    CHECK(name(3) == "Dana One" && name(4) == "Eli Two");
    CHECK(roster::GetInt(db.Record(*trmp, 1), *trmp->Find("TGID")) == 143 && roster::GetInt(db.Record(*trmp, 1), *trmp->Find("TRID")) == 1);
    std::vector<uint8_t> copy = db.Bytes();
    db.RefreshCrcs();
    CHECK(db.Bytes() == copy);
    uint8_t mac[20];
    static const uint8_t zero[16] = {};
    crypto::Hmac(zero, 16, reinterpret_cast<const uint8_t*>("Rost1"), 5, nullptr, 0, mac);
    CHECK(std::memcmp(save.data() + 0x11, mac, 20) == 0);
    crypto::Hmac(zero, 16, save.data() + 0x25, size, nullptr, 0, mac);
    CHECK(std::memcmp(save.data() + 0x25 + size, mac, 20) == 0);
    const size_t pad = 0x25 + size + 20;
    crypto::Hmac(zero, 16, save.data() + pad, save.size() - 20 - pad, nullptr, 0, mac);
    CHECK(std::memcmp(save.data() + save.size() - 20, mac, 20) == 0);

    // a header without the needed columns is an error, not a silent no-op
    std::istringstream bad("team,number\r\n1,2\r\n");
    CHECK(!roster::BuildRosterSave(disc, bad, save, rep, error));

    // install twice: the second backs up the first
    const fs::path dir = fs::temp_directory_path() / "ncaa_roster_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::path backed;
    CHECK(roster::InstallRosterSave(disc, save, dir / "title", dir / "backups", backed, error) && backed.empty());
    const fs::path folder = dir / "title" / "F02F301C3DB7";
    CHECK(fs::file_size(folder / "Rost-Rost1", ec) == 0x4000 && fs::file_size(folder / "SaveMeta.xbx", ec) == 36);
    {
        std::ifstream icon(folder / "saveimage.xbx", std::ios::binary);  // closed before the next install: Windows
        std::string ic((std::istreambuf_iterator<char>(icon)), std::istreambuf_iterator<char>());  // won't replace an open file
        CHECK(ic == std::string("XPR03\0\0\0", 8));
    }
    const bool again = roster::InstallRosterSave(disc, save, dir / "title", dir / "backups", backed, error);
    if (!again) std::fprintf(stderr, "second install: %s\n", error.c_str());
    CHECK(again && !backed.empty() && fs::exists(backed / "Rost-Rost1", ec));
    CHECK(roster::HasRosterSave(dir / "title"));
    const fs::path first_backup = backed;
    CHECK(roster::InstallRosterSave(disc, save, dir / "title", dir / "backups", backed, error) && backed != first_backup);
    fs::path removed;
    CHECK(roster::RemoveRosterSave(dir / "title", dir / "backups", removed, error) && !roster::HasRosterSave(dir / "title"));
    CHECK(!fs::exists(folder, ec));
    fs::remove_all(dir, ec);
}

// ---- console saves ----

using Bytes = std::vector<uint8_t>;

void Put16(Bytes& b, size_t at, uint32_t v) { b[at] = uint8_t(v), b[at + 1] = uint8_t(v >> 8); }
void PutBe16(Bytes& b, size_t at, uint32_t v) { b[at] = uint8_t(v >> 8), b[at + 1] = uint8_t(v); }
void PutBe32(Bytes& b, size_t at, uint32_t v) { PutBe16(b, at, v >> 16), PutBe16(b, at + 2, v & 0xFFFF); }
void Append(Bytes& to, const Bytes& b) { to.insert(to.end(), b.begin(), b.end()); }
Bytes Text(const char* s) { return Bytes(s, s + std::strlen(s)); }

// the player table with the id the console import needs
const std::vector<Field> kPlayId = [] {
    std::vector<Field> f = kPlay;
    f.push_back({"PGID", 3, 420, 14});
    return f;
}();

std::vector<uint8_t> Named(uint32_t id, uint32_t team, uint32_t jersey, uint32_t pos, const char* first, const char* last) {
    std::vector<uint8_t> r = Player(team, jersey, pos, last);
    roster::SetString(r.data(), kPlayId[0], first);
    roster::SetInt(r.data(), kPlayId[8], id);
    return r;
}
std::vector<uint8_t> Depth(uint32_t id, uint32_t team, uint32_t pos) {
    std::vector<uint8_t> r(4, 0);
    roster::SetInt(r.data(), kDcht[0], id), roster::SetInt(r.data(), kDcht[1], team), roster::SetInt(r.data(), kDcht[2], pos);
    return r;
}
std::vector<uint8_t> Team(uint32_t id, uint32_t index) {
    std::vector<uint8_t> r(4, 0);
    roster::SetInt(r.data(), kTrmp[0], id), roster::SetInt(r.data(), kTrmp[1], index);
    return r;
}

roster::DiscData ConsoleDisc() {
    roster::DiscData d = MakeDisc();
    d.template_dat = MakeDb({{"TRMP", 4, 4, kTrmp, {}}, {"DCHT", 4, 16, kDcht, {}}, {"PLAY", 60, 8, kPlayId, {}}});
    return d;
}

std::vector<TableSpec> ConsoleTables() {
    return {{"TRMP", 4, 4, kTrmp, {Team(1, 0), Team(143, 1)}},
            {"DCHT", 4, 16, kDcht, {Depth(10, 1, 0), Depth(16383, 143, 16), Depth(11, 1, 24)}},
            {"PLAY", 60, 8, kPlayId, {Named(10, 1, 16, 0, "Alex", "Quarterback"), Named(11, 1, 4, 17, "Abcdefghij", "O'Safety-Two"),
                                      Named(16383, 143, 7, 16, "Dana", "Corner")}}};
}

// the same database as a GameCube writes it (docs/roster-format.md)
Bytes BigEndian(const std::vector<TableSpec>& tables) {
    const Bytes le = MakeDb(tables);
    Bytes b(le.size(), 0);
    auto swap32 = [&](size_t at) { PutBe32(b, at, U32(le, at)); };
    std::memcpy(b.data(), le.data(), 4);
    b[4] = 1;
    swap32(8), swap32(16);
    PutBe32(b, 20, roster::Crc32Mpeg(b.data(), 20));
    const size_t index_end = 24 + 8 * tables.size();
    size_t p = index_end;
    for (size_t i = 0; i < tables.size(); i++) {
        const TableSpec& t = tables[i];
        swap32(24 + 8 * i), swap32(28 + 8 * i);
        for (size_t at = p + 4; at < p + 20; at += 4) swap32(at);
        PutBe16(b, p + 20, t.capacity), PutBe16(b, p + 22, uint32_t(t.records.size()));
        b[p + 28] = le[p + 28], b[p + 29] = le[p + 29];
        PutBe32(b, p + 36, roster::Crc32Mpeg(b.data() + p + 4, 32));
        const size_t data = p + 40 + 16 * t.fields.size(), end = p + t.Size();
        for (size_t at = p + 40; at < data; at += 4) swap32(at);
        for (size_t r = 0; r < t.records.size(); r++)
            for (const Field& f : t.fields) {
                uint8_t* out = b.data() + data + r * t.record_bytes;
                if (f.type < 2) {
                    std::memcpy(out + f.bit / 8, t.records[r].data() + f.bit / 8, f.bits / 8);
                    continue;
                }
                const uint32_t v = roster::GetInt(t.records[r].data(), f);
                for (uint32_t k = 0; k < f.bits; k++)
                    if (v >> (f.bits - 1 - k) & 1) out[(f.bit + k) >> 3] |= uint8_t(0x80 >> ((f.bit + k) & 7));
            }
        for (size_t at = end - 16 * t.indexes; at < end; at += 4) swap32(at);
        PutBe32(b, end, roster::Crc32Mpeg(b.data() + p + 40, end - p - 40));
        p = end;
    }
    PutBe32(b, index_end, roster::Crc32Mpeg(b.data() + 24, index_end - 24));
    return b;
}

struct ZipFile {
    std::string name;
    Bytes packed;
    uint32_t method, size;
};
Bytes MakeZip(const std::vector<ZipFile>& files) {
    Bytes z, dir;
    for (const ZipFile& f : files) {
        Bytes l(30, 0), c(46, 0);
        std::memcpy(l.data(), "PK\3\4", 4), std::memcpy(c.data(), "PK\1\2", 4);
        Put16(l, 26, uint32_t(f.name.size()));
        Put16(c, 10, f.method), Put32(c, 20, uint32_t(f.packed.size())), Put32(c, 24, f.size);
        Put16(c, 28, uint32_t(f.name.size())), Put32(c, 42, uint32_t(z.size()));
        Append(z, l), Append(z, Text(f.name.c_str())), Append(z, f.packed);
        Append(dir, c), Append(dir, Text(f.name.c_str()));
    }
    Bytes e(22, 0);
    std::memcpy(e.data(), "PK\5\6", 4);
    Put16(e, 10, uint32_t(files.size())), Put32(e, 12, uint32_t(dir.size())), Put32(e, 16, uint32_t(z.size()));
    Append(z, dir), Append(z, e);
    return z;
}

// an 8 MB PS2 card holding one save folder with one file, whose clusters run backwards; ecc: with the check bytes
Bytes MakePs2Card(const std::string& folder, const Bytes& file, bool ecc) {
    constexpr size_t C = 1024, kIfc = 8, kFat = 9, kAlloc = 41;
    Bytes d(8u << 20, 0);
    const char magic[] = "Sony PS2 Memory Card Format 1.2.0.0";
    std::memcpy(d.data(), magic, sizeof magic - 1);
    Put16(d, 0x28, 512), Put16(d, 0x2A, 2), Put32(d, 0x34, kAlloc), Put32(d, 0x3C, 0), Put32(d, 0x50, kIfc);
    for (size_t i = 0; i < 32; i++) Put32(d, kIfc * C + 4 * i, uint32_t(kFat + i));
    auto fat = [&](size_t n, uint32_t v) { Put32(d, kFat * C + 4 * n, v); };
    auto entry = [&](size_t cluster, size_t half, uint32_t mode, uint32_t len, uint32_t first, const std::string& name) {
        const size_t at = (kAlloc + cluster) * C + half * 512;
        Put16(d, at, mode), Put32(d, at + 4, len), Put32(d, at + 0x10, first);
        std::memcpy(d.data() + at + 0x40, name.data(), name.size());
    };
    // the root in clusters 0 and 5, the folder in 6 and 7, the file from 300 down
    entry(0, 0, 0x8427, 3, 0, "."), entry(0, 1, 0xA426, 0, 0, ".."), entry(5, 0, 0x8427, 3, 6, folder);
    fat(0, 0x80000005u), fat(5, 0xFFFFFFFFu);
    entry(6, 0, 0x8427, 0, 0, "."), entry(6, 1, 0xA426, 0, 0, ".."), entry(7, 0, 0x8417, uint32_t(file.size()), 300, folder);
    fat(6, 0x80000007u), fat(7, 0xFFFFFFFFu);
    const size_t n = (file.size() + C - 1) / C;
    for (size_t i = 0; i < n; i++) {
        std::memcpy(d.data() + (kAlloc + 300 - i) * C, file.data() + i * C, std::min(C, file.size() - i * C));
        fat(300 - i, i + 1 < n ? 0x80000000u | uint32_t(299 - i) : 0xFFFFFFFFu);
    }
    if (!ecc) return d;
    Bytes e;
    for (size_t i = 0; i < d.size(); i += 512) e.insert(e.end(), d.begin() + ptrdiff_t(i), d.begin() + ptrdiff_t(i + 512)), e.resize(e.size() + 16, 0xEE);
    return e;
}

// a 4 Mbit GameCube card with one save, its blocks out of order; the second directory and map are the newer ones
Bytes MakeGcCard(Bytes save) {
    constexpr size_t B = 0x2000;
    Bytes d(64 * B, 0xFF);
    PutBe16(d, 0x22, 4);
    save.resize((save.size() + B - 1) / B * B, 0);
    const size_t n = save.size() / B, dir = 2 * B, map = 4 * B;
    PutBe16(d, B + 0x1FFA, 7), PutBe16(d, dir + 0x1FFA, 8), PutBe16(d, 3 * B + 4, 7), PutBe16(d, map + 4, 8);
    std::memcpy(d.data() + dir, "GNXE69", 6);
    std::memset(d.data() + dir + 8, 0, 32);
    std::memcpy(d.data() + dir + 8, "TestRoster", 10);
    PutBe16(d, dir + 0x36, 40), PutBe16(d, dir + 0x38, uint32_t(n));
    for (size_t i = 0; i < n; i++) {
        std::memcpy(d.data() + (40 - i) * B, save.data() + i * B, B);
        PutBe16(d, map + 0xA + 2 * (40 - i - 5), i + 1 < n ? uint32_t(39 - i) : 0xFFFF);
    }
    return d;
}

void TestConsole() {
    const roster::DiscData disc = ConsoleDisc();
    const Bytes db = MakeDb(ConsoleTables()), big = BigEndian(ConsoleTables());
    std::string error;
    roster::ConsoleReport rep;
    roster::SaveFile save, want;

    // a file with the database somewhere inside: .psv, .psu, .gci. Every byte of the database comes through.
    Bytes psv(0x154, 0);
    Append(psv, db), psv.resize(psv.size() + 50, 0);
    CHECK(roster::BuildFromConsole(disc, psv, want, rep, error) && rep.console == "PlayStation 2" && rep.players == 3 && rep.named == 3 && rep.cleaned == 0);
    CHECK(want.bytes.size() == 0x4000 && std::equal(db.begin(), db.end(), want.bytes.begin() + 0x25));
    // the game's own save, read back, gives itself
    CHECK(roster::BuildFromConsole(disc, want.bytes, save, rep, error) && rep.console == "Xbox" && save.bytes == want.bytes);

    auto same = [&](const Bytes& file, const char* console) {
        error.clear();
        const bool ok = roster::BuildFromConsole(disc, file, save, rep, error);
        if (!ok) std::fprintf(stderr, "%s: %s\n", console, error.c_str());
        return ok && save.bytes == want.bytes && save.kind == "Rost" && save.name == "Rost1" && rep.console == console;
    };
    Bytes gci(0x40, 0);
    Append(gci, Text("GNXE69")), Append(gci, big);
    CHECK(same(gci, "GameCube"));
    CHECK(same(MakeGcCard(big), "GameCube") && rep.name == "GNXE69/TestRoster");
    CHECK(same(MakePs2Card("BASLUS-20719RTest", db, false), "PlayStation 2") && rep.name == "BASLUS-20719RTest/BASLUS-20719RTest");
    CHECK(same(MakePs2Card("BASLUS-20719RTest", db, true), "PlayStation 2"));
    const Bytes zip = MakeZip({{"readme.txt", Text("hello"), 0, 5}, {"a/save.psv", psv, 0, uint32_t(psv.size())}});
    CHECK(same(zip, "PlayStation 2") && rep.name == "a/save.psv");

    // what is not a roster, or not one the game could use
    auto refused = [&](const Bytes& file, const char* why) {
        error.clear();
        const bool ok = roster::BuildFromConsole(disc, file, save, rep, error);
        if (ok || error.find(why) == std::string::npos) std::fprintf(stderr, "wanted \"%s\", got \"%s\"\n", why, error.c_str());
        return !ok && error.find(why) != std::string::npos;
    };
    CHECK(refused({}, "no NCAA Football 2004 roster") && refused(Text("some text"), "no NCAA Football 2004 roster"));
    CHECK(refused(Text("xx BASLUS-20719LClass03"), "draft class") && refused(Text("BASLUS-99999Rost"), "another PS2 game"));
    CHECK(refused(MakeDb({{"GOPT", 4, 1, kTrmp, {}}, {"SOPT", 4, 1, kTrmp, {}}}), "settings save"));
    for (const Bytes* d : {&db, &big}) {
        Bytes bad = *d;
        bad[bad.size() - 200] ^= 1;
        CHECK(refused(bad, "damaged"));
        CHECK(refused(Bytes(d->begin(), d->end() - 40), "no NCAA Football 2004 roster"));  // cut short
    }
    auto with = [&](auto change) {
        std::vector<TableSpec> t = ConsoleTables();
        change(t);
        return MakeDb(t);
    };
    CHECK(refused(with([](auto& t) { t[2].fields[0].bits = 72; }), "laid out differently"));
    CHECK(refused(with([](auto& t) { t[0].records.pop_back(); }), "teams are not"));
    CHECK(refused(with([](auto& t) { t[2].records[1] = Named(10, 1, 4, 17, "A", "B"); }), "listed twice"));
    CHECK(refused(with([](auto& t) { t[2].records[1] = Named(11, 1, 4, 21, "A", "B"); }), "wrong team or position"));
    CHECK(refused(with([](auto& t) { t[2].records[1] = Named(11, 2, 4, 17, "A", "B"); }), "wrong team or position"));
    CHECK(refused(with([](auto& t) { t[1].records[0] = Depth(12, 1, 0); }), "depth charts"));
    CHECK(refused(with([](auto& t) { t[1].records[0] = Depth(10, 143, 0); }), "depth charts"));
    CHECK(refused(with([](auto& t) { t[2].records.pop_back(), t[1].records.erase(t[1].records.begin() + 1); }), "without players"));
    CHECK(roster::BuildFromConsole(disc, with([](auto& t) { t[2].records[0] = Named(10, 1, 16, 0, "Al\x1C" "ex", "Quarterback"); }), save, rep, error) &&
          rep.cleaned == 1 && save.bytes == want.bytes);
    Bytes cut = zip;
    cut.resize(cut.size() - 30);
    CHECK(refused(cut, ".zip"));
    Bytes locked = zip;
    for (size_t i = 0; i + 4 < locked.size(); i++)
        if (std::memcmp(locked.data() + i, "PK\1\2", 4) == 0) locked[i + 8] = 1;
    CHECK(refused(locked, "password"));

    // damaged files: anything may be refused, nothing may crash or hang (CI's sanitizer build watches the memory)
    std::mt19937 rng(2004);
    Bytes max = Text("Ps2PowerSave");
    max.resize(0x5C, 0), Put32(max, 0x50, 3004), Put32(max, 0x54, 1), Put32(max, 0x58, 5000);
    for (int i = 0; i < 3000; i++) max.push_back(uint8_t(rng()));
    Bytes deflated(4000, 0);
    for (uint8_t& c : deflated) c = uint8_t(rng());
    const std::vector<Bytes> seeds = {psv, gci, want.bytes, zip, max, MakeZip({{"x", deflated, 8, 9000}})};
    for (const Bytes& seed : seeds)
        for (int i = 0; i < 400; i++) {
            Bytes f = seed;
            for (uint32_t k = 0, n = 1 + rng() % 8; k < n; k++) f[rng() % (i % 2 ? std::min<size_t>(f.size(), 700) : f.size())] = uint8_t(rng());
            if (i % 5 == 0) f.resize(rng() % f.size());
            roster::BuildFromConsole(disc, f, save, rep, error);
        }
    for (const Bytes& card : {MakePs2Card("BASLUS-20719RTest", db, false), MakeGcCard(big)})
        for (int i = 0; i < 40; i++) {
            Bytes f = card;
            for (int k = 0; k < 40; k++) f[rng() % 0xC000] = uint8_t(rng());
            roster::BuildFromConsole(disc, f, save, rep, error);
        }
}

void TestSchool() {
    // the folders the game itself made for these names
    CHECK(roster::SaveFolder("Rost-Rost1") == "F02F301C3DB7" && roster::SaveFolder("Sett-Sett1") == "68363DF35DAC");
    CHECK(roster::SaveFolder("Dyn-Dyn1") == "19D6A7777D2E" && roster::SaveFolder("CrSchl-TIB") == "2672829F45B7");
    // a school whose tables aren't the game's is refused; a real one can't be made here without the game's layout
    const roster::DiscData disc = ConsoleDisc();
    roster::SaveFile save;
    roster::ConsoleReport rep;
    std::string error;
    for (const Bytes& b : {MakeDb({{"CTTB", 4, 1, kTrmp, {}}}), BigEndian({{"CTTB", 4, 1, kTrmp, {}}, {"CTPL", 4, 1, kTrmp, {}}})})
        CHECK(!roster::BuildFromConsole(disc, b, save, rep, error) && error.find("laid out differently") != std::string::npos);
    // a .max whose header promises more than the file has
    Bytes max = Text("Ps2PowerSave");
    max.resize(3000, 0), Put32(max, 0x50, 9000), Put32(max, 0x54, 1), Put32(max, 0x58, 5000);
    CHECK(!roster::BuildFromConsole(disc, max, save, rep, error) && error.find("cut short") != std::string::npos);
    // another kind of save goes to its own folder with its own icon, beside the roster
    const fs::path dir = fs::temp_directory_path() / "ncaa_school_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    save.kind = "CrSchl", save.name = "TIB", save.icon = 1, save.bytes = Bytes(0x4000, 7);
    fs::path backed;
    CHECK(roster::InstallSave(disc, save, dir / "title", dir / "backups", backed, error) && backed.empty());
    CHECK(fs::file_size(dir / "title" / "2672829F45B7" / "CrSchl-TIB", ec) == 0x4000 && !roster::HasRosterSave(dir / "title"));
    CHECK(roster::InstallSave(disc, save, dir / "title", dir / "backups", backed, error) && fs::exists(backed / "CrSchl-TIB", ec));
    fs::remove_all(dir, ec);
}

void TestDynasty() {
    // one table of each kind: plain, indexed, and one that keeps no records; a field of bytes among the others
    const std::vector<Field> team = {{"TGID", 3, 3, 9}, {"JJNM", 1, 16, 24}, {"TDNA", 0, 40, 24}};
    auto tables = [&](uint32_t n) {
        std::vector<TableSpec> t = {{"COCH", 4, 3, kTrmp, {}}, {"DCHT", 4, 6, kDcht, {}}, {"PLAY", 60, 4, kPlayId, {}, 2},
                                    {"TEAM", 8, 3, team, {}, 1}, {"SCHD", 4, 2, kTrmp, {}},  {"SCHT", 4, 9, kTrmp, {}, 0, false}};
        for (uint32_t i = 0; i < n; i++) {
            std::vector<uint8_t> r(8, 0);
            roster::SetInt(r.data(), team[0], 100 + i);
            r[2] = 0xFE, r[3] = 7, r[4] = uint8_t(i);
            roster::SetString(r.data(), team[2], "abc");
            t[3].records.push_back(r);
            t[2].records.push_back(Named(i, 511, i, 3, "Any", "Body"));  // on no team, as after a season
            t[0].records.push_back(Team(i, 3 - i));
        }
        return t;
    };
    roster::DiscData disc = ConsoleDisc();
    const Bytes empty = MakeDb(tables(0)), db = MakeDb(tables(2)), big = BigEndian(tables(2));
    Append(disc.template_dat, empty);
    roster::SaveFile a, b;
    roster::ConsoleReport rep;
    std::string error;
    CHECK(roster::BuildFromConsole(disc, db, a, rep, error) && rep.dynasty && rep.players == 2 && a.kind == "Dyn" && a.name == "Dyn1");
    CHECK(a.bytes.size() == 0x278000 && std::equal(db.begin(), db.end(), a.bytes.begin() + 0x25));
    CHECK(roster::BuildFromConsole(disc, big, b, rep, error) && rep.dynasty && rep.console == "GameCube" && a.bytes == b.bytes);
    CHECK(roster::BuildFromConsole(disc, a.bytes, b, rep, error) && rep.console == "Xbox" && a.bytes == b.bytes);
    std::vector<TableSpec> other = tables(2);
    other[4].capacity = 3;
    CHECK(!roster::BuildFromConsole(disc, MakeDb(other), b, rep, error) && error.find("laid out differently") != std::string::npos);
    Bytes bad = db;
    bad[bad.size() - 100] ^= 4;
    CHECK(!roster::BuildFromConsole(disc, bad, b, rep, error) && error.find("damaged") != std::string::npos);

    // in the off-season a second database follows: at once on the PS2, after the first one's signature on the Xbox
    const std::vector<TableSpec> prospects = {{"RCPT", 4, 3, kTrmp, {Team(1, 2)}}, {"RCFN", 4, 2, kTrmp, {}, 0, true, 9},
                                              {"RCST", 4, 2, kTrmp, {}, 1}, {"RCLN", 4, 2, kTrmp, {}, 0, true, 5}};
    std::vector<TableSpec> no_prospects = prospects;
    no_prospects[0].records.clear(), no_prospects[0].stored = false;  // the empty one leaves the slots out
    const Bytes second = MakeDb(prospects);
    Bytes both = db;
    Append(both, second);
    CHECK(!roster::BuildFromConsole(disc, both, b, rep, error) && error.find("laid out differently") != std::string::npos);
    Append(disc.template_dat, MakeDb(no_prospects));
    CHECK(roster::BuildFromConsole(disc, both, b, rep, error) && rep.dynasty && rep.saves == 1 && b.bytes.size() == 0x278000);
    const auto at = b.bytes.begin() + 0x25 + ptrdiff_t(db.size());
    CHECK(std::equal(a.bytes.begin(), a.bytes.begin() + 0x25 + ptrdiff_t(db.size()) + 20, b.bytes.begin()));
    CHECK(std::equal(second.begin(), second.end(), at + 20));
    roster::SaveFile again;
    CHECK(roster::BuildFromConsole(disc, b.bytes, again, rep, error) && rep.console == "Xbox" && again.bytes == b.bytes);
    bad = both;
    bad[bad.size() - 7] ^= 4;  // in the text of the last table
    CHECK(!roster::BuildFromConsole(disc, bad, b, rep, error) && error.find("damaged") != std::string::npos);
    CHECK(!roster::BuildFromConsole(disc, Bytes(both.begin(), both.end() - 30), b, rep, error) && error.find("damaged") != std::string::npos);

    // a second Dynasty gets a name of its own; the same one again keeps its name; nothing is replaced
    const fs::path dir = fs::temp_directory_path() / "ncaa_dynasty_test";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::path backed;
    CHECK(roster::FreeName(a, "Dyn", dir) == "Dyn1" && roster::InstallSave(disc, a, dir, {}, backed, error));
    CHECK(roster::FreeName(a, "Dyn", dir) == "Dyn1");
    CHECK(roster::BuildFromConsole(disc, MakeDb(tables(1)), b, rep, error) && roster::FreeName(b, "Dyn", dir) == "Dyn2");
    roster::Rename(b, "Dyn2");
    CHECK(roster::InstallSave(disc, b, dir, {}, backed, error) && fs::exists(dir / roster::SaveFolder("Dyn-Dyn2") / "Dyn-Dyn2", ec));
    CHECK(roster::BuildFromConsole(disc, b.bytes, a, rep, error) && a.name == "Dyn2" && a.bytes == b.bytes);  // named inside too
    fs::remove_all(dir, ec);
}

void TestInflate() {
    // forty numbered lines  by zlib: once with its own codes, once with the fixed ones, once stored
    const Bytes dynamic = {69, 208, 187, 17, 195, 48, 12, 131, 225, 222, 83, 120, 4, 2, 212, 115, 160, 212, 185, 147,
        179, 255, 165, 240, 17, 232, 254, 74, 31, 133, 243, 125, 126, 159, 115, 199, 117, 222, 152, 21, 104, 85, 132,
        106, 85, 101, 175, 106, 84, 237, 170, 62, 170, 70, 234, 97, 19, 50, 150, 140, 45, 99, 203, 64, 8, 1, 232, 20,
        3, 202, 65, 166, 15, 15, 167, 191, 211, 101, 97, 192, 105, 109, 90, 91, 214, 150, 181, 45, 141, 145, 30, 39,
        156, 210, 72, 175, 151, 158, 47, 165, 177, 73, 99, 167, 83, 26, 135, 181, 153, 215, 31};
    const Bytes fixed = {43, 202, 47, 46, 73, 45, 82, 48, 224, 42, 130, 48, 204, 97, 12, 67, 19, 24, 203, 200, 16,
        206, 178, 128, 177, 140, 77, 97, 44, 19, 35, 56, 203, 18, 198, 50, 53, 131, 177, 204, 140, 225, 6, 35, 172,
        128, 219, 97, 1, 183, 195, 18, 110, 135, 37, 220, 14, 67, 3, 184, 37, 134, 134, 70, 8, 38, 220, 26, 67, 35,
        184, 61, 134, 198, 198, 8, 135, 27, 32, 152, 8, 239, 152, 194, 237, 50, 52, 51, 68, 48, 17, 182, 153, 35,
        108, 179, 64, 216, 102, 129, 176, 205, 18, 110, 155, 145, 129, 49, 34, 112, 12, 16, 76, 184, 109, 70, 70,
        136, 208, 51, 70, 4, 159, 49, 220, 54, 35, 19, 184, 109, 70, 166, 70, 8, 38, 220, 54, 35, 51, 132, 109, 230,
        198, 92, 0};
    std::string text;
    for (int i = 0; i < 40; i++) text += "roster " + std::to_string(i * 7) + "\n";
    Bytes out;
    for (const Bytes& d : {dynamic, fixed}) {
        CHECK(roster::Inflate(d.data(), d.size(), text.size(), out) && std::string(out.begin(), out.end()) == text);
        CHECK(!roster::Inflate(d.data(), d.size(), text.size() - 1, out) && !roster::Inflate(d.data(), d.size() / 2, text.size(), out));
    }
    const Bytes stored = {1, 3, 0, 0xFC, 0xFF, 'a', 'b', 'c'};
    CHECK(roster::Inflate(stored.data(), stored.size(), 3, out) && out == Text("abc"));
}

void TestSheets() {
    // the same sheet as the spreadsheet programs write it
    const roster::DiscData disc = MakeDisc();
    std::string error;
    roster::ImportReport rep;
    Bytes want, save;
    const std::string sheet = "team_id,jersey,position,first_name,last_name\r\n1,16,QB,Jose,Munoz-O'Neil\r\n";
    std::istringstream plain(sheet);
    CHECK(roster::BuildRosterSave(disc, plain, want, rep, error) && rep.applied == 1);
    auto same = [&](const std::string& s) {
        std::istringstream in(s);
        return roster::BuildRosterSave(disc, in, save, rep, error) && rep.applied == 1 && rep.problems.empty() && save == want;
    };
    auto swap = [](std::string s, char a, const std::string& b) {
        std::string o;
        for (char c : s) o += c == a ? b : std::string(1, c);
        return o;
    };
    CHECK(same(swap(sheet, ',', ";")) && same(swap(sheet, ',', "\t")));
    CHECK(same(swap(sheet, '\n', "")) && same(swap(sheet, '\r', "")));  // old Mac and Unix line ends
    std::string le = "\xFF\xFE", be = "\xFE\xFF";
    for (char c : swap(sheet, ',', "\t")) le += c, le += '\0', be += '\0', be += c;
    CHECK(same(le) && same(be));
    CHECK(same("team_id,jersey,position,first_name,last_name\n1,16,QB,Jos\xC3\xA9,Mu\xC3\xB1oz\xE2\x80\x93O\xE2\x80\x99Neil\n"));
    CHECK(same("team_id,jersey,position,first_name,last_name\n1,16,QB,Jos\xE9,Mu\xF1oz\x96O\x92Neil\n"));
    CHECK(roster::PlainName("\xC3\x98stergaard") == "Ostergaard" && roster::PlainName("\xE5\xB1\xB1") == "\xE5\xB1\xB1");
    CHECK(roster::IsSheet("a/b.CSV") && !roster::IsSheet("Rost-Rost1") && !roster::IsSheet("x.psv"));
}

}  // namespace

int main() {
    TestCrc();
    TestBits();
    TestDb();
    TestCsv();
    TestImport();
    TestSheets();
    TestInflate();
    TestConsole();
    TestSchool();
    TestDynasty();
    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_roster: all checks passed\n");
    return 0;
}
