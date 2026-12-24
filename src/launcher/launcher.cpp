// College Football 2004's startup menu (docs/launcher.md), built on the SDK's menu (runtime/menu): the Gridiron
// theme, its backdrop and title lockup, the rules for recommended settings, and its Rosters screen, with the browse
// modes that pick a roster file and a folder for the template. Home, Choose Game, the file browser, Settings,
// Graphics, the first-start offer and the exit sequence are the SDK's.
#include "launcher/launcher.h"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/log.h"
#include "menu/menu.h"
#include "roster/roster.h"

extern bool g_show_fps;  // settings.toml show_fps (src/common/game_info.cpp)
extern bool g_hardware_checked;  // settings.toml hardware_checked: the first-run offer has been answered

namespace launcher {

namespace {

namespace fs = std::filesystem;
using namespace menu;

// Gridiron's colour tokens (the design system's tokens.json)
constexpr ImU32 kBg = IM_COL32(0x0b, 0x16, 0x12, 255), kSurface = IM_COL32(0x12, 0x24, 0x1c, 255);
constexpr ImU32 kRaised = IM_COL32(0x1a, 0x33, 0x28, 255), kHairline = IM_COL32(0xe9, 0xef, 0xe6, 0x2e);
constexpr ImU32 kInk = IM_COL32(0xee, 0xf3, 0xea, 255), kInkFaint = IM_COL32(0xa6, 0xb7, 0xaa, 255);
constexpr ImU32 kAccent = IM_COL32(0xf2, 0xb3, 0x3d, 255), kAccentInk = IM_COL32(0x1a, 0x12, 0x04, 255);
constexpr ImU32 kBrand = IM_COL32(0x2f, 0x7d, 0x4f, 255), kBrand2 = IM_COL32(0x1e, 0x3a, 0x5f, 255);
constexpr ImU32 kGood = IM_COL32(0x6f, 0xd0, 0x8c, 255), kBad = IM_COL32(0xff, 0x7a, 0x6b, 255), kWarn = kAccent;
constexpr ImU32 kScrim = IM_COL32(0x05, 0x09, 0x07, 0x99);

Canvas& c = menu::canvas;
ImFont*& g_title = menu::fonts.title;
ImFont*& g_heavy = menu::fonts.heavy;
ImFont*& g_number = menu::fonts.number;
ImFont*& g_body = menu::fonts.body;
ImFont*& g_medium = menu::fonts.medium;

// ---- state ----

// the game's own screen (the SDK's are Home and those below 0)
constexpr int kRostersScreen = 1;

struct Job {  // a slow step (reading the disc, writing a roster) off the window's thread
    bool ok = false;
    std::string headline;
    std::vector<std::string> lines;
};

int g_focus_rosters = 0;

std::future<Job> g_working;
std::string g_working_what;
Job g_last;               // the last roster step's outcome, shown on the Rosters screen
bool g_has_last = false;
bool g_roster_installed = false;
bool g_confirm_remove = false;

fs::path TitleDir() { return app::HddDir() / "E" / "UDATA" / "45410035"; }
fs::path BackupDir() { return app::HddDir().parent_path() / "roster-backups"; }

bool Busy() { return g_working.valid() && g_working.wait_for(std::chrono::seconds(0)) != std::future_status::ready; }

void Start(std::string what, std::function<Job()> fn) {
    g_working_what = std::move(what);
    // the standard library's file calls can throw (a drive pulled out halfway): a message then, not a closed launcher
    g_working = std::async(std::launch::async, [fn = std::move(fn)]() -> Job {
        try {
            return fn();
        } catch (const std::exception& e) {
            LOGW("launcher: roster step failed: %s", e.what());
            return {false, "That didn't work", {"A file could not be read or written. The log has the details."}};
        }
    });
}

Job MakeTemplate(std::string game, std::string out) {
    Job j;
    roster::DiscData disc;
    std::string error;
    if (!roster::LoadDisc(app::PathFromUtf8(game), disc, error)) return {false, "Could not read the game", {error}};
    std::ofstream f(app::PathFromUtf8(out), std::ios::binary);
    if (!f) return {false, "Could not write the template", {out}};
    if (!roster::WriteTemplate(disc, f, error)) return {false, "Could not make the template", {error}};
    f.close();
    if (!f) return {false, "Could not write the template", {"Is the drive full?"}};
    j.ok = true;
    j.headline = "Names sheet saved";
    j.lines = {app::Utf8(app::PathFromUtf8(out).filename()),
               "Fill in the first and last names, save it as CSV, then choose Load a filled sheet."};
    LOGR("launcher: roster template written to %s", out.c_str());
    return j;
}

Job Import(std::string game, std::string csv_path) {
    roster::DiscData disc;
    std::string error;
    if (!roster::LoadDisc(app::PathFromUtf8(game), disc, error)) return {false, "Could not read the game", {error}};
    std::ifstream csv(app::PathFromUtf8(csv_path), std::ios::binary);
    if (!csv) return {false, "Could not read the roster", {csv_path}};
    std::vector<uint8_t> save;
    roster::ImportReport rep;
    if (!roster::BuildRosterSave(disc, csv, save, rep, error)) return {false, "Not a roster template", {error}};
    LOGR("launcher: roster %s: %d rows, %d with names, %d players renamed, %zu problem(s)", csv_path.c_str(), rep.rows,
         rep.named, rep.applied, rep.problems.size());
    for (const std::string& p : rep.problems) LOGR("launcher: roster %s", p.c_str());
    if (rep.applied == 0) {
        Job j{false, "No names to import", {}};
        j.lines.push_back(std::to_string(rep.rows) + " rows read, none with a usable name. Nothing was changed.");
        for (size_t i = 0; i < rep.problems.size() && i < 6; i++) j.lines.push_back(rep.problems[i]);
        return j;
    }
    fs::path backed_up;
    if (!roster::InstallRosterSave(disc, save, TitleDir(), BackupDir(), backed_up, error))
        return {false, "Could not save the roster", {error}};
    Job j{true, std::to_string(rep.applied) + " players renamed", {}};
    j.lines.push_back("The game loads this roster when it starts.");
    if (!backed_up.empty()) j.lines.push_back("The previous roster was copied to roster-backups.");
    if (!rep.problems.empty()) {
        j.lines.push_back(std::to_string(rep.problems.size()) + " row(s) skipped (all are listed in the log):");
        for (size_t i = 0; i < rep.problems.size() && i < 5; i++) j.lines.push_back(rep.problems[i]);
    }
    return j;
}

// a roster, created school or Dynasty saved by this game on a console, in any of the files such saves are passed around in
Job ImportConsole(std::string game, std::string path) {
    roster::DiscData disc;
    std::string error;
    if (!roster::LoadDisc(app::PathFromUtf8(game), disc, error)) return {false, "Could not read the game", {error}};
    const fs::path p = app::PathFromUtf8(path);
    std::error_code ec;
    const uintmax_t size = fs::file_size(p, ec);
    std::ifstream f(p, std::ios::binary);
    if (ec || !f) return {false, "Could not read the file", {path}};
    if (size > 256u << 20) return {false, "Not a save", {"This file is far larger than any save or memory card."}};
    const std::vector<uint8_t> bytes{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    roster::SaveFile save;
    roster::ConsoleReport rep;
    if (!roster::BuildFromConsole(disc, bytes, save, rep, error)) {
        LOGR("launcher: roster save %s: %s", path.c_str(), error.c_str());
        error[0] = char(std::toupper(uint8_t(error[0])));
        return {false, "Nothing loaded", {error + ".", "Nothing was changed."}};
    }
    LOGR("launcher: roster save %s: %s, \"%s\", %s, %d players, %d with first names, %d cleaned, %d save(s) in the file", path.c_str(),
         rep.console.c_str(), rep.name.c_str(), rep.dynasty ? "Dynasty" : rep.school.empty() ? "roster" : rep.school.c_str(), rep.players, rep.named, rep.cleaned,
         rep.saves);
    if (rep.dynasty) roster::Rename(save, roster::FreeName(save, "Dyn", TitleDir()));  // never over another Dynasty
    fs::path backed_up;
    const char* const kind = rep.dynasty ? "Dynasty" : rep.school.empty() ? "roster" : "school";
    const std::string file = save.kind + "-" + save.name;
    const bool there = rep.dynasty && fs::exists(TitleDir() / roster::SaveFolder(file) / file, ec);
    if (!roster::InstallSave(disc, save, TitleDir(), BackupDir(), backed_up, error))
        return {false, std::string("Could not save the ") + kind, {error}};
    Job j{true, rep.console + " " + kind + (there ? " already loaded" : rep.dynasty || !rep.school.empty() ? " added" : " loaded"), {}};
    if (rep.dynasty) {
        // the name is taken only by this same Dynasty
        j.lines.push_back(there ? "The same Dynasty was already here as " + save.name + "." : "It's saved as " + save.name + ", beside any others.");
        j.lines.push_back("In the game: Game Modes, Dynasty Mode, Load.");
        return j;
    }
    if (!rep.school.empty()) {
        j.lines.push_back(rep.school + ", " + std::to_string(rep.players) + " players.");
        j.lines.push_back("From the next start it's among the teams in the game.");
    } else j.lines.push_back(std::to_string(rep.players) + " players, " + std::to_string(rep.named) + " with full names. The game uses it from its next start.");
    if (rep.saves > 1) j.lines.push_back("The file holds " + std::to_string(rep.saves) + " saves. This is the first.");
    if (!backed_up.empty()) j.lines.push_back("The one it replaced was copied to roster-backups.");
    return j;
}

Job Remove() {
    fs::path backed_up;
    std::string error;
    if (!roster::RemoveRosterSave(TitleDir(), BackupDir(), backed_up, error)) return {false, "Could not remove the roster", {error}};
    LOGR("launcher: custom roster removed, copy in %s", app::Utf8(backed_up).c_str());
    return {true, "Default roster restored", {"Your custom roster was copied to roster-backups first."}};
}


// ---- drawing ----

// Gridiron's backdrop: night turf, two stadium-light glows and faint yard lines in perspective. Drawn over the whole
// window, in window fractions, so it fills any shape.
void DrawBackdrop() {
    const float w = c.win_w, h = c.win_h;
    c.dl->AddRectFilled({0, 0}, {w, h}, kBg);
    Glow({w * 0.75f, h * 0.10f}, {w * 0.42f, h * 0.55f}, kBrand2, 0.63f);
    Glow({w * 0.10f, h * 1.10f}, {w * 0.36f, h * 0.36f}, kBrand, 0.54f);
    const float lines[5][2] = {{0.125f, 0.3125f}, {0.333f, 0.4375f}, {0.542f, 0.5625f}, {0.75f, 0.6875f}, {0.958f, 0.8125f}};
    for (const auto& l : lines) c.dl->AddLine({w * l[0], h}, {w * l[1], 0}, Alpha(kInk, 0.07f), 1.0f);
    c.dl->AddLine({0, h * 0.796f}, {w, h * 0.796f}, Alpha(kInk, 0.05f), 1.0f);
}

// the title lockup on Home: the name in two lines and the year beside it, underlined; returns its bottom edge
float DrawLockup(float x, float y, const char* eyebrow) {
    if (eyebrow && *eyebrow) Eyebrow(x, y, eyebrow);
    const float px = 58;
    Text(g_heavy, px, x, y + 20, kInk, "COLLEGE");
    Text(g_heavy, px, x, y + 20 + px * 0.9f, kInk, "FOOTBALL");
    const float nx = x + TextWidth(g_heavy, px, "FOOTBALL") + 14, npx = 76, ny = y + 20 + px * 0.9f - 14;
    Text(g_number, npx, nx, ny, kAccent, "2004");
    c.dl->AddRectFilled(c.P(nx + 4, ny + npx * 0.86f), c.P(nx + TextWidth(g_number, npx, "2004"), ny + npx * 0.86f + 3),
                        Alpha(kInk, 0.85f), c.S(2));
    return std::max(y + 20 + px * 0.9f + px, ny + npx * 0.86f + 3);
}

// ---- recommended settings (issue #11): the rules, from measured runs ----

Rule Row(Rule::Machine m, uint64_t min_gpu_mib, uint32_t max_display_h, app::DisplayMode display, uint32_t msaa,
         uint32_t aniso, const char* basis, uint32_t render_percent = 100) {
    Rule r;
    r.machine = m, r.min_gpu_mib = min_gpu_mib, r.max_display_h = max_display_h;
    r.values.display = display, r.values.msaa = msaa, r.values.aniso = aniso, r.values.basis = basis;
    r.values.render_percent = render_percent;
    return r;
}

Rules MakeRules() {
    using M = Rule::Machine;
    constexpr app::DisplayMode kBorderless = app::DisplayMode::Borderless;
    Rules r;
    r.rows = {Row(M::SteamDeck, 0, 0, app::DisplayMode::Fullscreen, 2, 4,
                  "Measured on a Steam Deck: a full game at a steady 60 with these."),
              // 11 GiB, not 12: a 12 GB card can report slightly less. Memory stands in for speed here.
              Row(M::Discrete, 11 * 1024, 0, kBorderless, 8, 16,
                  "Tested on a similar card at up to 4K: a steady 60 with these."),
              Row(M::Discrete, 6 * 1024, 1440, kBorderless, 8, 16,
                  "Tested on a similar card at up to 1440p: a steady 60 with these."),
              Row(M::Discrete, 6 * 1024, 0, kBorderless, 4, 16,
                  "Above 1440p, 8x is only tested on a faster card, so 4x."),
              Row(M::Discrete, 0, 0, kBorderless, 4, 8, "Tested on a similar card: well within 60 at these."),
              // Vulkan on a Radeon Vega 8 at 1080 lines: 11 ms a frame without anti-aliasing, 20 with 2x. Taller
              // displays are drawn at about 1080 lines.
              Row(M::Integrated, 0, 1200, kBorderless, 0, 4,
                  "Tested on similar graphics at 1080p: a steady 60 with these."),
              Row(M::Integrated, 0, 1600, kBorderless, 0, 4,
                  "Similar graphics hold 60 at about 1080 lines, so a lower render scale on this display.", 75),
              Row(M::Integrated, 0, 0, kBorderless, 0, 4,
                  "Similar graphics hold 60 at about 1080 lines, so a lower render scale on this display.", 50)};
    r.no_match = "The graphics card couldn't be read, so the game's own look.";
    r.low_ram_mib = 8 * 1024, r.low_ram_max_msaa = 2;
    return r;
}

// ---- the roster files: the browse modes for the template's folder and the filled-in file ----

// a name that is not taken yet in a folder: roster-template.csv, roster-template-2.csv, ...
std::string TemplateIn(const std::string& folder) {
    const fs::path dir = app::PathFromUtf8(folder);
    std::error_code ec;
    fs::path out = dir / "roster-template.csv";
    for (int n = 2; fs::exists(out, ec) && n < 1000; n++) out = dir / ("roster-template-" + std::to_string(n) + ".csv");
    return app::Utf8(out);
}

const BrowseMode& TemplateMode() {
    static const BrowseMode m = [] {
        BrowseMode b;
        b.title = "Save the names sheet";
        b.choose_label = "Save it here";
        b.choose_hint = "roster-template.csv";
        b.help = "Open the folder to save in, then choose Save it here.";
        b.history = "roster";  // the template and the import start in the same folder
        b.dialog_name = "CSV spreadsheet";
        b.dialog_filters = "csv";
        b.dialog_save = true;
        b.chosen = [](const std::string& path, bool from_dialog) {
            std::string out = path;
            if (!from_dialog) out = TemplateIn(path);
            else if (app::PathFromUtf8(out).extension().empty()) out += ".csv";
            g_has_last = false;
            Start("Making the template...", [game = menu::GamePath(), out] { return MakeTemplate(game, out); });
            menu::screen = kRostersScreen;
        };
        return b;
    }();
    return m;
}

const BrowseMode& ImportMode() {
    static const BrowseMode m = [] {
        BrowseMode b;
        b.title = "Load a filled sheet";
        b.extensions = {".CSV"};
        b.kinds = {{".CSV", "Spreadsheet"}};
        b.help = "Pick the names sheet you filled in (.csv).";
        b.history = "roster";
        b.dialog_name = "CSV spreadsheet";
        b.dialog_filters = "csv";
        b.chosen = [](const std::string& path, bool) {
            g_has_last = false;
            Start("Importing the roster...", [game = menu::GamePath(), path] { return Import(game, path); });
            menu::screen = kRostersScreen;
        };
        return b;
    }();
    return m;
}

// Xbox saves have no file ending (Rost-Rost1), nor do a PS2 save's own files, so a file without one is listed when it
// starts as they do: a database after an Xbox save's name and signature, or at once
bool LooksLikeSave(const fs::path& p) {
    if (!p.extension().empty()) return true;
    std::ifstream f(p, std::ios::binary);
    char b[0x29] = {};
    f.read(b, sizeof(b));
    return f && (std::memcmp(b, "DB\0\x08", 4) == 0 || std::memcmp(b + 0x25, "DB\0\x08", 4) == 0);
}

const BrowseMode& ConsoleMode() {
    static const BrowseMode m = [] {
        BrowseMode b;
        b.title = "Load a console save";
        b.kinds = {{".PSV", "PS2 save"},      {".MAX", "PS2 save"},      {".PSU", "PS2 save"},
                   {".XPS", "PS2 save"},      {".SPS", "PS2 save"},      {".PS2", "PS2 memory card"}, {".GCI", "GameCube save"},
                   {".GCS", "GameCube save"},  {".SAV", "GameCube save"}, {".RAW", "GameCube memory card"}, {".GCP", "GameCube memory card"},
                   {".ZIP", "Zip file"},       {"", "Save"}};
        for (const auto& [ext, words] : b.kinds) b.extensions.push_back(ext);
        b.shown = LooksLikeSave;
        b.help = "Pick a roster, a created school or a Dynasty saved by this game on an Xbox, a PS2 or a GameCube. It can be inside a .zip.";
        b.history = "console-roster";
        b.dialog_name = "Console save";
        b.dialog_filters = "*";
        b.chosen = [](const std::string& path, bool) {
            g_has_last = false;
            Start("Loading the save...", [game = menu::GamePath(), path] { return ImportConsole(game, path); });
            menu::screen = kRostersScreen;
        };
        return b;
    }();
    return m;
}

void RostersScreen(app::Launcher&, bool input) {
    DrawTitle("Rosters");
    std::vector<Item> items = {{"Load a console save..."},
                               {"Save a blank names sheet..."},
                               {"Load a filled sheet..."},
                               {g_confirm_remove ? "Select again to confirm" : "Reset to the game's roster", g_roster_installed,
                                g_roster_installed ? "" : "None loaded"}};
    const int focus_before = g_focus_rosters;
    const int chosen = Menu(g_focus_rosters, items, input);
    if (g_focus_rosters != focus_before) g_confirm_remove = false;
    std::vector<Line> lines;
    if (Busy()) {
        lines = {{g_working_what, kInk, true}};
    } else if (g_has_last) {
        lines.push_back({g_last.headline, g_last.ok ? kGood : kBad, true});
        for (const std::string& s : g_last.lines) lines.push_back({s});
    } else {
        switch (g_focus_rosters) {
        case 0:
            lines = {{"Load a roster, a Create-A-School school or a Dynasty saved by this game on an Xbox, a PS2 or a "
                      "GameCube."},
                     {""},
                     {"Files from the console or a save site work as they are, zipped or not. Anything replaced is backed "
                      "up first."}};
            break;
        case 1:
            lines = {{"1. Save the sheet: a spreadsheet (CSV) of every player, by school, number and position."},
                     {"2. Fill in first and last names: up to 10 and 12 letters."},
                     {"3. Load it. The game uses the names from its next start."}};
            break;
        case 2:
            lines = {{"Load the sheet you filled in. Rows left blank keep the game's names."},
                     {""},
                     {"Names you loaded before are backed up first."}};
            break;
        case 3:
            lines = {{"Go back to the game's own players. The roster you loaded is backed up first, to the "
                      "roster-backups folder."}};
            break;
        default: break;
        }
    }
    lines.push_back({""});
    lines.push_back({"Rosters stay on this computer."});
    Panel("Rosters", lines);
    DrawBar({{'A', "Enter", "Select"}, {'B', "Esc", "Back"}});
    switch (chosen) {
    case 0: Browse(ConsoleMode(), kRostersScreen); break;
    case 1: Browse(TemplateMode(), kRostersScreen); break;
    case 2: Browse(ImportMode(), kRostersScreen); break;
    case 3:
        if (!g_confirm_remove) {
            g_confirm_remove = true;
        } else {
            g_confirm_remove = false;
            Start("Restoring the default roster...", [] { return Remove(); });
        }
        break;
    default: break;
    }
    if (Back(input)) menu::screen = menu::kHome, g_confirm_remove = false;
}


void Setup(app::Launcher&) { g_roster_installed = roster::HasRosterSave(TitleDir()); }


// The menu, as the SDK draws it: Gridiron, and Rosters between Game and Settings
const menu::Game& Description() {
    static const menu::Game g = [] {
        menu::Game m;
        m.theme = {kBg, kSurface, kRaised, kHairline, kInk, kInkFaint, kAccent, kAccentInk, kBrand, kBrand2, kGood, kBad, kWarn, kScrim};
        m.backdrop = DrawBackdrop;
        m.lockup = DrawLockup;
        m.show_fps = &g_show_fps;
        m.hardware_checked = &g_hardware_checked;
        m.rules = MakeRules();
        m.msaa_text = "Smooths jagged edges and keeps thin, distant yard lines from breaking up. "
                      "4x is a good balance; 8x costs more. Off is the original look.";
        m.aniso_text = "Sharpens textures seen at a low angle, such as the turf and the yard lines "
                       "far down the field. It costs very little. Game default keeps the game's own "
                       "filtering.";
        m.other_release = "This build was made from the USA release, and another will most likely crash.";
        m.play_extra = [] {
            std::vector<Line> l;
            if (g_roster_installed) l.push_back({"Your roster is loaded."});
            return l;
        };
        m.items = {{"Rosters", menu::GameFound, "Rosters",
                    [] {
                        std::vector<Line> lines = {{g_roster_installed ? "Your roster is loaded" : "The game's own roster (no names)", kInk, true},
                                                   {""},
                                                   {"Load a roster, a created school or a Dynasty from an Xbox, PS2 or GameCube save, or name the players from a "
                                                    "spreadsheet."}};
                        if (!menu::GameFound()) lines.push_back({"Choose the game disc first: the players come from it.", kBad});
                        return lines;
                    },
                    [] {
                        menu::screen = kRostersScreen;
                        g_has_last = false;
                    }}};
        m.setup = Setup;
        m.poll = [](app::Launcher&) {
            if (g_working.valid() && g_working.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                g_last = g_working.get();
                g_has_last = true;
                g_roster_installed = roster::HasRosterSave(TitleDir());
            }
        };
        m.busy = Busy;
        m.draw = [](app::Launcher& l, int screen, bool input) {
            if (screen == kRostersScreen) RostersScreen(l, input);
            else menu::screen = menu::kHome;
        };
        return m;
    }();
    return g;
}

}  // namespace

bool Wanted() {
    for (const char* v : {"NCAA_HEADLESS", "NCAA_AUTOSTART", "NCAA_STEP"})
        if (const char* s = std::getenv(v); s && *s) return false;
    return true;
}

void Frame(app::Launcher& l) { menu::Frame(l, Description()); }
const menu::Game& Look() { return Description(); }
void Prepare(app::Prepare& p) { menu::PrepareFrame(p, Description()); }

}  // namespace launcher
