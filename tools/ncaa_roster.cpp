// ncaa_roster: custom roster template and import (docs/rosters.md)
//   ncaa_roster template <game> <out.csv>          one row per default player, names blank
//   ncaa_roster check    <game> <file>             report what an import would do, change nothing
//   ncaa_roster import   <game> <file> [--hdd <dir>] [--no-backup]
// <file> is a filled-in template (.csv, .txt or .tsv), or a roster, created school or Dynasty saved on an Xbox, a PS2 or a
// GameCube.
// <game> is the disc image (.iso), the extracted game folder, or default.xbe. The import writes the
// roster save into <hdd>/E/UDATA/45410035 (default: the hdd folder beside this program, where NCAA2004
// keeps its saves) and backs up the roster save it replaces into <hdd>/../roster-backups/.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "roster/roster.h"

namespace fs = std::filesystem;

namespace {

int Usage() {
    std::fprintf(stderr,
                 "usage:\n"
                 "  ncaa_roster template <game> <out.csv>\n"
                 "  ncaa_roster check    <game> <file>\n"
                 "  ncaa_roster import   <game> <file> [--hdd <dir>] [--no-backup]\n"
                 "<file>: a filled-in template (.csv), or a roster, created school or Dynasty saved on an Xbox, a PS2 or a\n"
                 "        GameCube\n"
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
    roster::SaveFile save;
    roster::ImportReport report;
    roster::ConsoleReport console;
    std::string error;
    const bool sheet = roster::IsSheet(file);
    if (sheet ? !roster::BuildRosterSave(disc, in, save.bytes, report, error)
              : !roster::BuildFromConsole(disc, {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()}, save, console, error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (sheet) Report(report);
    else {
        std::printf(console.dynasty ? "%s %s%s%s: %d players\n" : "%s %s%s%s: %d players, %d with first names\n", console.console.c_str(),
                    console.dynasty ? "Dynasty" : console.school.empty() ? "roster" : ("created school " + console.school).c_str(), console.name.empty() ? "" : ", from ",
                    console.name.c_str(), console.players, console.named);
        if (console.cleaned) std::printf("  %d name(s) had characters the game can't show; those were left out\n", console.cleaned);
        if (console.saves > 1) std::printf("  the file holds %d rosters, schools and Dynasties; this is the first\n", console.saves);
    }
    if (cmd == "check") return 0;
    if (sheet && report.applied == 0) {
        std::fprintf(stderr, "error: no names to import; nothing written\n");
        return 1;
    }
    const fs::path title = hdd / "E" / "UDATA" / "45410035";
    if (console.dynasty) roster::Rename(save, roster::FreeName(save, "Dyn", title));  // never over another Dynasty
    fs::path backed_up;
    if (!roster::InstallSave(disc, save, title, backup ? hdd.parent_path() / "roster-backups" : fs::path(), backed_up,
                                   error)) {
        std::fprintf(stderr, "error: %s\n", error.c_str());
        return 1;
    }
    if (!backed_up.empty()) std::printf("the save it replaced is in %s\n", backed_up.string().c_str());
    const std::string folder = roster::SaveFolder(save.kind + "-" + save.name);
    std::printf("saved to %s; %s\n", (title / folder).string().c_str(),
                console.dynasty ? ("in the game, load the Dynasty " + save.name).c_str()
                : console.school.empty() ? "the game loads it at its next start" : "it is among the teams from the game's next start");
    return 0;
}
