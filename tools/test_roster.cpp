// Tests for src/roster on synthetic databases (no game data): CRCs, bit fields, CSV, the template, the import and
// the installed save. Built and run by CI's host-tools jobs.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "kernel/crypto.h"
#include "roster/roster.h"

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
};

// a DB block in the game's layout (docs/roster-format.md), CRCs filled in
std::vector<uint8_t> MakeDb(const std::vector<TableSpec>& tables) {
    const size_t index_end = 24 + 8 * tables.size();
    std::vector<size_t> pos;
    size_t at = index_end;
    for (const auto& t : tables) {
        pos.push_back(at);
        at += 40 + 16 * t.fields.size() + size_t(t.capacity) * t.record_bytes;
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
    CHECK(save.size() == 0x6C000 && std::memcmp(save.data(), "Rost1", 5) == 0);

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
    CHECK(fs::file_size(folder / "Rost-Rost1", ec) == 0x6C000 && fs::file_size(folder / "SaveMeta.xbx", ec) == 36);
    {
        std::ifstream icon(folder / "saveimage.xbx", std::ios::binary);  // closed before the next install: Windows
        std::string ic((std::istreambuf_iterator<char>(icon)), std::istreambuf_iterator<char>());  // won't replace an open file
        CHECK(ic == std::string("XPR03\0\0\0", 8));
    }
    const bool again = roster::InstallRosterSave(disc, save, dir / "title", dir / "backups", backed, error);
    if (!again) std::fprintf(stderr, "second install: %s\n", error.c_str());
    CHECK(again && !backed.empty() && fs::exists(backed / "Rost-Rost1", ec));
    CHECK(roster::HasRosterSave(dir / "title"));
    fs::path removed;
    CHECK(roster::RemoveRosterSave(dir / "title", dir / "backups", removed, error) && !roster::HasRosterSave(dir / "title"));
    CHECK(!fs::exists(folder, ec));
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    TestCrc();
    TestBits();
    TestDb();
    TestCsv();
    TestImport();
    if (g_failed) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("test_roster: all checks passed\n");
    return 0;
}
