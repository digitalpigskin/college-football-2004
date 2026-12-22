#pragma once
// Custom rosters: a template of the game's default players, generated from the player's own disc, and an
// import that puts names from a filled-in template into a roster save the game loads at boot.
// Formats: docs/roster-format.md. No game data is built in; everything comes from the disc at run time.
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

namespace roster {

// ---- EA table database ("DB" block) ----

struct Field {
    std::string name;
    uint32_t type = 0;  // 0 string, else an unsigned bit field
    uint32_t bit = 0;
    uint32_t bits = 0;
};

struct Table {
    std::string name;
    size_t pos = 0;   // table header, from the start of the DB block
    size_t data = 0;  // first record slot
    uint32_t record_bytes = 0;
    uint32_t capacity = 0;  // record slots, 0 for a table that keeps none in the file
    uint32_t count = 0;
    size_t tail = 0;  // index definitions after the last slot
    std::vector<Field> fields;
    bool usable = true;  // false when its records or fields do not fit the layout this code knows; Db::Find skips it
    const Field* Find(std::string_view field) const;
    size_t End() const { return data + size_t(capacity) * record_bytes + tail; }  // where the table's CRC sits
};

// CRC-32/MPEG-2: polynomial 0x04C11DB7, most significant bit first, initial value 0xFFFFFFFF, no final XOR
uint32_t Crc32Mpeg(const uint8_t* data, size_t size);

// read and write a field of one record (rec points at record_bytes bytes)
uint32_t GetInt(const uint8_t* rec, const Field& f);
void SetInt(uint8_t* rec, const Field& f, uint32_t value);
std::string GetString(const uint8_t* rec, const Field& f);
void SetString(uint8_t* rec, const Field& f, std::string_view value);  // NUL-padded, cut to the field

class Db {
public:
    // bytes starts with "DB" 00 08; the block is copied
    bool Parse(const uint8_t* bytes, size_t size, std::string& error);
    const Table* Find(std::string_view table) const;
    std::vector<uint8_t>& Bytes() { return bytes_; }
    const std::vector<uint8_t>& Bytes() const { return bytes_; }
    uint8_t* Record(const Table& t, uint32_t i) { return bytes_.data() + t.data + size_t(i) * t.record_bytes; }
    const uint8_t* Record(const Table& t, uint32_t i) const { return bytes_.data() + t.data + size_t(i) * t.record_bytes; }
    void SetCount(const Table& t, uint32_t count);  // the header's record count; the caller keeps it <= capacity
    void RefreshCrcs();                             // every CRC, after records or counts change; needs every table usable
    const std::vector<Table>& Tables() const { return tables_; }

private:
    std::vector<uint8_t> bytes_;
    std::vector<Table> tables_;
    uint32_t index_count_ = 0;
};

// every "DB" block in buf whose table names are exactly `tables`, in order; offsets into buf
std::vector<size_t> FindDbs(const std::vector<uint8_t>& buf, const std::vector<std::string>& tables);

// ---- the game's data ----

inline constexpr int kFirstNameMax = 10;  // PFNA holds 10 bytes; the game shows 10 letters without a NUL
inline constexpr int kLastNameMax = 12;   // PLNA holds 13; 12 letters and a NUL
const char* PositionName(uint32_t pos);   // "QB" ... "P", or "?"
int PositionFromName(std::string_view name);  // -1 when unknown

struct DiscData {
    std::vector<uint8_t> template_dat;  // Data/TEMPLATE.DAT
    std::vector<uint8_t> roster_dat;    // Data/ROSTPS2.DAT
    std::vector<uint8_t> icons_dat;     // Data/ICONS.DAT
};

// game: a disc image (.iso, including xiso), a folder holding the extracted game (or its Data folder), or
// default.xbe in such a folder
bool LoadDisc(const std::filesystem::path& game, DiscData& out, std::string& error);

struct Player {
    uint32_t team = 0, jersey = 0, position = 0, year = 0, height = 0, weight = 0;  // weight in pounds
    std::string first, last;
};
struct School {
    uint32_t team = 0;
    std::string name, nickname;
};

bool DefaultPlayers(const DiscData& disc, std::vector<Player>& out, std::string& error);  // disc order
bool Schools(const DiscData& disc, std::vector<School>& out, std::string& error);

// ---- template and import ----

// the CSV template: one row per default player, names blank
bool WriteTemplate(const DiscData& disc, std::ostream& csv, std::string& error);

struct ImportReport {
    int rows = 0;      // data rows read
    int named = 0;     // rows with a first or last name
    int applied = 0;   // players renamed
    std::vector<std::string> problems;  // "line N: ..." for each row that was not applied
};

// a complete Rost-Rost1 file: the disc's default roster with the CSV's names. Fails only when the disc data
// or the CSV header is unusable; row problems are reported and skipped.
bool BuildRosterSave(const DiscData& disc, std::istream& csv, std::vector<uint8_t>& save, ImportReport& report,
                     std::string& error);

// a filled-in template, by its name's ending (.csv, .txt, .tsv); anything else is taken as a console's save
bool IsSheet(const std::filesystem::path& file);

// a save file of the game's, ready to install
struct SaveFile {
    std::string kind = "Rost";   // the game's word for the kind of save
    std::string name = "Rost1";  // the save's name; the file is <kind>-<name>
    uint32_t icon = 3;           // ICONS.DAT entry shown for it
    std::vector<uint8_t> bytes;
};
// the folder the Xbox library keeps a save in: its name (<kind>-<name>) as one number modulo a prime, in hexadecimal
std::string SaveFolder(std::string_view file);

struct ConsoleReport {
    std::string school;   // a created school's name and nickname ("Testville Testers"); empty for the other kinds
    bool dynasty = false;
    std::string console;  // "Xbox", "PlayStation 2" or "GameCube"
    std::string name;     // the save's name in the file, if it has one
    int saves = 0;        // rosters, created schools and Dynasties in the file; the first is taken
    int players = 0;
    int named = 0;    // players with a first name; the game's own have none
    int cleaned = 0;  // players whose name had bytes the game can't show, dropped
};

// a roster (players, ratings and depth charts), a Create-A-School school or a Dynasty saved by this game on an Xbox, a PS2 or a
// GameCube, as a save file of the recomp's. file: the save as it was copied off the console, or packed (unpack.h says
// how). Fails, saying why, for anything else: other saves, other games, a damaged file, one the game could not use.
bool BuildFromConsole(const DiscData& disc, const std::vector<uint8_t>& file, SaveFile& save, ConsoleReport& report,
                      std::string& error);

// writes the save into <title_dir>/F02F301C3DB7 (title_dir is .../UDATA/45410035), with SaveMeta.xbx and the
// roster icon from the disc. An existing roster save is first copied to <backup_dir>/<time>/ when backup_dir is
// not empty; backed_up says where.
bool InstallRosterSave(const DiscData& disc, const std::vector<uint8_t>& save, const std::filesystem::path& title_dir,
                       const std::filesystem::path& backup_dir, std::filesystem::path& backed_up, std::string& error);
// gives a save another name, in the file too
void Rename(SaveFile& save, const std::string& name);
// the same for any save file: its own folder, and only a save of the same kind and name is replaced
bool InstallSave(const DiscData& disc, const SaveFile& save, const std::filesystem::path& title_dir,
                 const std::filesystem::path& backup_dir, std::filesystem::path& backed_up, std::string& error);
// a name the title folder has no save of this kind under yet, for a save that must not replace another (a Dynasty): the
// save's own, or the first free <base>1, <base>2, ...; also its own when that very save is there already
std::string FreeName(const SaveFile& save, const std::string& base, const std::filesystem::path& title_dir);
// a roster save is installed in <title_dir>/F02F301C3DB7
bool HasRosterSave(const std::filesystem::path& title_dir);
// deletes it, after the same backup as InstallRosterSave; the game then starts with its default roster
bool RemoveRosterSave(const std::filesystem::path& title_dir, const std::filesystem::path& backup_dir,
                      std::filesystem::path& backed_up, std::string& error);

// CSV fields of one line; quotes as RFC 4180. Exposed for tests.
std::vector<std::string> SplitCsvLine(std::string_view line, char sep = ',');
// a name in the game's letters where that is only a matter of accents and typographic marks: "José" is "Jose"
std::string PlainName(std::string_view name);
// a name check: printable ASCII letters, digits, space, . ' - only, and within max letters; empty is valid
bool ValidName(std::string_view name, int max, std::string& why);

}  // namespace roster
