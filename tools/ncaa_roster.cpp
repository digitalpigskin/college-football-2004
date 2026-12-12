// ncaa_roster: custom roster template and import (docs/rosters.md)
//   ncaa_roster template <game> <out.csv>          one row per default player, names blank
//   ncaa_roster check    <game> <in.csv>           report what an import would do, change nothing
//   ncaa_roster import   <game> <in.csv> [--hdd <dir>] [--no-backup]
// <game> is the disc image (.iso), the extracted game folder, or default.xbe. The import writes the
// roster save into <hdd>/E/UDATA/45410035 (default: the hdd folder beside this program, where NCAA2004
// keeps its saves) and backs up the roster save it replaces into <hdd>/../roster-backups/.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "roster/roster.h"

namespace fs = std::filesystem;

namespace {

int Usage() {
    std::fprintf(stderr,
                 "usage:\n"
                 "  ncaa_roster template <game> <out.csv>\n"
                 "  ncaa_roster check    <game> <in.csv>\n"
                 "  ncaa_roster import   <game> <in.csv> [--hdd <dir>] [--no-backup]\n"
                 "<game>: the disc image (.iso), the extracted game folder, or default.xbe\n");
    return 2;
}

fs::path ExeDir(const char* argv0) {
    std::error_code ec;
    fs::path p = fs::canonical("/proc/self/exe", ec);
    if (ec) p = fs::absolute(argv0, ec);
    return p.parent_path();
}

bool Load(const fs::path& game, roster::DiscData& disc) {
    std::string error;
    if (roster::LoadDisc(game, disc, error)) return true;
    std::fprintf(stderr, "error: %s\n", error.c_str());
    return false;
}

void Report(const roster::ImportReport& r) {
    std::printf("%d rows, %d with names, %d players renamed\n", r.rows, r.named, r.applied);
    const size_t shown = std::min<size_t>(r.problems.size(), 50);
    for (size_t i = 0; i < shown; i++) std::printf("  skipped %s\n", r.problems[i].c_str());
    if (r.problems.size() > shown) std::printf("  ... and %zu more\n", r.problems.size() - shown);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) return Usage();
    const std::string cmd = argv[1];
    const fs::path game = argv[2], file = argv[3];
    roster::DiscData disc;

    if (cmd == "template") {
        if (argc != 4 || !Load(game, disc)) return argc != 4 ? Usage() : 1;
        std::ofstream out(file, std::ios::binary);
        std::string error;
        if (!out || !roster::WriteTemplate(disc, out, error)) {
            std::fprintf(stderr, "error: %s\n", out ? error.c_str() : ("cannot write " + file.string()).c_str());
            return 1;
        }
        std::printf("wrote %s\n", file.string().c_str());
        return 0;
    }

    if (cmd != "check" && cmd != "import") return Usage();
    fs::path hdd = ExeDir(argv[0]) / "hdd";
    bool backup = true;
    for (int i = 4; i < argc; i++) {
        if (cmd == "import" && !std::strcmp(argv[i], "--hdd") && i + 1 < argc) hdd = argv[++i];
        else if (cmd == "import" && !std::strcmp(argv[i], "--no-backup")) backup = false;
        else return Usage();
    }
    if (!Load(game, disc)) return 1;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        std::fprintf(stderr, "error: cannot read %s\n", file.string().c_str());
        return 1;
    }
    std::vector<uint8_t> save;
    roster::ImportReport report;
    std::string error;
    if (!roster::BuildRosterSave(disc, in, save, report, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    Report(report);
    if (cmd == "check") return 0;
    if (report.applied == 0) {
        std::fprintf(stderr, "error: no names to import; nothing written\n");
        return 1;
    }
    const fs::path title = hdd / "E" / "UDATA" / "45410035";
    fs::path backed_up;
    if (!roster::InstallRosterSave(disc, save, title, backup ? hdd.parent_path() / "roster-backups" : fs::path(), backed_up,
                                   error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (!backed_up.empty()) std::printf("the previous roster save is in %s\n", backed_up.string().c_str());
    std::printf("roster saved to %s; the game loads it at its next start\n", (title / "F02F301C3DB7").string().c_str());
    return 0;
}
