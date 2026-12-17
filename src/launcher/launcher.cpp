// College Football 2004's startup menu (docs/launcher.md), built on the SDK's menu (runtime/menu): the Gridiron
// theme, its backdrop and title lockup, the rules for recommended settings, and the screens of its own: choosing the
// game, the file browser, and making and importing custom rosters. Home, Settings, Graphics, the first-start offer
// and the exit sequence are the SDK's.
#include "launcher/launcher.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <imgui.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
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

// the game's own screens (the SDK's are Home and those below 0)
constexpr int kGameScreen = 1, kRostersScreen = 2, kBrowseScreen = 3;
enum class Pick { None, DiscImage, Template, Import };

struct Job {  // a slow step (reading the disc, writing a roster) off the window's thread
    bool ok = false;
    std::string headline;
    std::vector<std::string> lines;
};

int g_focus[3] = {0, 0, 0};  // the Game, Rosters and browser screens
Pick g_pick = Pick::None;

std::string g_game;            // UTF-8: the place the game is looked for
bool g_game_chosen = false;    // from the launcher or the settings file, not the assets folder
app::GameProbe g_probe{app::GameMatch::None, {}, "looking for the game..."};
std::future<app::GameProbe> g_probing;

std::future<Job> g_working;
std::string g_working_what;
Job g_last;               // the last roster step's outcome, shown on the Rosters screen
bool g_has_last = false;
bool g_roster_installed = false;
bool g_confirm_remove = false;

fs::path TitleDir() { return app::HddDir() / "E" / "UDATA" / "45410035"; }
fs::path BackupDir() { return app::HddDir().parent_path() / "roster-backups"; }

void Probe(std::string where) {
    g_game = where;
    g_probe = {app::GameMatch::None, {}, "checking..."};
    g_probing = std::async(std::launch::async, [where] { return app::ProbeGame(app::PathFromUtf8(where)); });
}

bool Busy() {
    return (g_probing.valid() && g_probing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) ||
           (g_working.valid() && g_working.wait_for(std::chrono::seconds(0)) != std::future_status::ready);
}

bool GameReady() { return g_probe.match == app::GameMatch::This; }

void Start(std::string what, std::function<Job()> fn) {
    g_working_what = std::move(what);
    g_working = std::async(std::launch::async, std::move(fn));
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
    j.ok = true;
    j.headline = "Template saved";
    j.lines = {app::Utf8(app::PathFromUtf8(out).filename()),
               "Fill in first_name and last_name, save it as CSV, then choose Import Roster."};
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
    Glow({w * 0.75f, h * 0.10f}, {w * 0.42f, h * 0.55f}, kBrand2, 0.45f);
    Glow({w * 0.10f, h * 1.10f}, {w * 0.36f, h * 0.36f}, kBrand, 0.35f);
    const float lines[5][2] = {{0.125f, 0.3125f}, {0.333f, 0.4375f}, {0.542f, 0.5625f}, {0.75f, 0.6875f}, {0.958f, 0.8125f}};
    for (const auto& l : lines) c.dl->AddLine({w * l[0], h}, {w * l[1], 0}, Alpha(kInk, 0.07f), 1.0f);
    c.dl->AddLine({0, h * 0.796f}, {w, h * 0.796f}, Alpha(kInk, 0.05f), 1.0f);
}

// the title lockup on Home: the name in two lines and the year beside it, underlined
void DrawLockup(float x, float y, const char* eyebrow) {
    Eyebrow(x, y, eyebrow);
    const float px = 58;
    Text(g_heavy, px, x, y + 20, kInk, "COLLEGE");
    Text(g_heavy, px, x, y + 20 + px * 0.9f, kInk, "FOOTBALL");
    const float nx = x + TextWidth(g_heavy, px, "FOOTBALL") + 14, npx = 76, ny = y + 20 + px * 0.9f - 14;
    Text(g_number, npx, nx, ny, kAccent, "2004");
    c.dl->AddRectFilled(c.P(nx + 4, ny + npx * 0.86f), c.P(nx + TextWidth(g_number, npx, "2004"), ny + npx * 0.86f + 3),
                        Alpha(kInk, 0.85f), c.S(2));
}

std::string ShortPath(const std::string& p) {
    fs::path path = app::PathFromUtf8(p);
    std::string name = app::Utf8(path.filename());
    std::string parent = app::Utf8(path.parent_path());
    if (parent.size() > 44) parent = "..." + parent.substr(parent.size() - 41);
    return name + "  (" + parent + ")";
}

std::vector<Line> GameLines() {
    std::vector<Line> l;
    if (g_game.empty()) {
        l.push_back({"No game chosen yet.", kBad, true});
        l.push_back({"Choose your disc image (.iso or .xiso), the folder of an extracted game, or its default.xbe."});
        return l;
    }
    switch (g_probe.match) {
    case app::GameMatch::This: l.push_back({"Ready: " + g_probe.what, kGood, true}); break;
    case app::GameMatch::Other: l.push_back({"A different release of the game", kWarn, true}); break;
    case app::GameMatch::Incomplete: l.push_back({"The game's data files are missing", kWarn, true}); break;
    case app::GameMatch::None: l.push_back({Busy() ? "Checking..." : "No game found here", Busy() ? kInk : kBad, true}); break;
    }
    l.push_back({ShortPath(app::Utf8(g_probe.name.empty() ? app::PathFromUtf8(g_game) : g_probe.name))});
    if (g_probe.match == app::GameMatch::Other)
        l.push_back({"This build was made from the USA release, and another will most likely crash."});
    if (g_probe.match == app::GameMatch::Incomplete)
        l.push_back({"Only default.xbe is here. Choose the disc image instead, or extract all of the disc's files."});
    return l;
}

// ---- recommended settings (issue #178): the rules, from measured runs ----

Rule Row(Rule::Machine m, uint64_t min_gpu_mib, uint32_t max_display_h, app::DisplayMode display, uint32_t msaa,
         uint32_t aniso, const char* basis) {
    Rule r;
    r.machine = m, r.min_gpu_mib = min_gpu_mib, r.max_display_h = max_display_h;
    r.values.display = display, r.values.msaa = msaa, r.values.aniso = aniso, r.values.basis = basis;
    return r;
}

Rules MakeRules() {
    using M = Rule::Machine;
    constexpr app::DisplayMode kBorderless = app::DisplayMode::Borderless;
    Rules r;
    r.rows = {Row(M::SteamDeck, 0, 0, app::DisplayMode::Fullscreen, 2, 4,
                  "A starting guess for the Steam Deck: not yet measured there."),
              Row(M::Discrete, 6 * 1024, 1440, kBorderless, 8, 16,
                  "Tested on a similar card at up to 1440p: a steady 60 with these."),
              Row(M::Discrete, 6 * 1024, 0, kBorderless, 4, 16,
                  "Tested on a similar card: 8x isn't tested yet above 1440p, so 4x."),
              Row(M::Discrete, 0, 0, kBorderless, 4, 8, "Tested on a similar card: well within 60 at these."),
              Row(M::Integrated, 0, 0, kBorderless, 2, 4, "Tested on similar graphics at 1080p: a steady 60 with these.")};
    r.no_match = "The graphics card couldn't be read, so the game's own look.";
    r.low_ram_mib = 8 * 1024, r.low_ram_max_msaa = 2;
    return r;
}

// ---- the file browser: every pick works from a pad; the system's dialog stays one button away ----

enum class Browse { Game, Csv, SaveFolder };

struct Entry {
    enum Kind { Choose, Up, Folder, File, Place } kind;
    std::string label;
    fs::path path;
};

struct Browser {
    Browse mode = Browse::Game;
    int back = menu::kHome;  // where B leaves to
    bool places = false;         // the list of starting places rather than a folder
    fs::path dir;
    std::vector<Entry> entries;
    int focus = 0, top = 0;
    std::string error;
} g_br;

fs::path g_last_dirs[2];  // this session: the game's, and the roster files' (template and import share one)
fs::path& LastDir(Browse mode) { return g_last_dirs[mode == Browse::Game ? 0 : 1]; }

fs::path HomeDir() {
    for (const char* v : {"USERPROFILE", "HOME"})
        if (const char* h = std::getenv(v); h && *h) return app::PathFromUtf8(h);
    return {};
}

bool Matches(Browse mode, const fs::path& p) {
    std::string ext = Upper(app::Utf8(p.extension()));
    if (mode == Browse::Game) return ext == ".ISO" || ext == ".XISO" || ext == ".XBE";
    if (mode == Browse::Csv) return ext == ".CSV";
    return false;
}

void LoadPlaces() {
    g_br.places = true;
    g_br.error.clear();
    g_br.entries.clear();
    std::error_code ec;
    auto add = [&](const std::string& label, const fs::path& p) {
        if (p.empty() || !fs::is_directory(p, ec)) return;
        for (const Entry& e : g_br.entries)
            if (e.path == p) return;
        g_br.entries.push_back({Entry::Place, label, p});
    };
    if (!LastDir(g_br.mode).empty()) add("Last Folder Used", LastDir(g_br.mode));
    if (!g_game.empty()) {
        fs::path gp = app::PathFromUtf8(g_game);
        add("Where Your Game Is", fs::is_directory(gp, ec) ? gp : gp.parent_path());
    }
    const fs::path home = HomeDir();
    add("Home", home);
    for (const char* sub : {"Desktop", "Documents", "Downloads", "Games"}) add(sub, home / sub);
    add("This Program's Folder", app::ExeDir());
#if defined(_WIN32)
    // drive letters from the system's list, without touching the media: probing an empty card reader or a
    // disconnected network drive can block for seconds. Network drives are listed, not checked.
    const DWORD drives = GetLogicalDrives();
    for (int d = 0; d < 26; d++) {
        if (!(drives & (1u << d))) continue;
        const wchar_t root[] = {wchar_t(L'A' + d), L':', L'\\', 0};
        const UINT type = GetDriveTypeW(root);
        if (type == DRIVE_NO_ROOT_DIR || type == DRIVE_UNKNOWN) continue;
        const std::string letter = std::string(1, char('A' + d)) + ":";
        const char* kind = type == DRIVE_REMOTE ? "Network " : type == DRIVE_REMOVABLE ? "Removable " : type == DRIVE_CDROM ? "Disc " : "Drive ";
        g_br.entries.push_back({Entry::Place, kind + letter, fs::path(root)});
    }
#else
    // removable and other mounted drives, then the whole file system
    for (const fs::path base : {fs::path("/run/media") / app::PathFromUtf8(std::getenv("USER") ? std::getenv("USER") : ""),
                                fs::path("/media"), fs::path("/mnt")})
        for (const auto& e : fs::directory_iterator(base, fs::directory_options::skip_permission_denied, ec))
            if (e.is_directory(ec)) add("Drive " + app::Utf8(e.path().filename()), e.path());
    add("Computer (/)", fs::path("/"));
#endif
    g_br.focus = g_br.top = 0;
}

void LoadDir(const fs::path& dir) {
    g_br.places = false;
    g_br.dir = dir;
    g_br.error.clear();
    g_br.entries.clear();
    if (g_br.mode == Browse::SaveFolder) g_br.entries.push_back({Entry::Choose, "Save the Template Here", dir});
    if (g_br.mode == Browse::Game) g_br.entries.push_back({Entry::Choose, "Use This Folder", dir});
    {
        const fs::path parent = dir.parent_path();
        const bool top = parent.empty() || parent == dir;
        std::string pname = top ? std::string() : app::Utf8(parent.filename());
        if (!top && pname.empty()) pname = app::Utf8(parent);  // a drive or /
        g_br.entries.push_back({Entry::Up, top ? "Up to Places" : "Up to " + pname, top ? fs::path() : parent});
    }
    std::vector<Entry> folders, files;
    std::error_code ec;
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end;
    if (ec) g_br.error = "This folder cannot be opened.";
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code ec2;
        const std::string name = app::Utf8(it->path().filename());
        if (name.empty() || name[0] == '.' || name[0] == '$') continue;  // hidden and system entries
        if (it->is_directory(ec2)) folders.push_back({Entry::Folder, name, it->path()});
        else if (it->is_regular_file(ec2) && Matches(g_br.mode, it->path())) files.push_back({Entry::File, name, it->path()});
    }
    auto by_name = [](const Entry& a, const Entry& b) { return Upper(a.label) < Upper(b.label); };
    std::sort(folders.begin(), folders.end(), by_name);
    std::sort(files.begin(), files.end(), by_name);
    for (auto* v : {&folders, &files}) g_br.entries.insert(g_br.entries.end(), v->begin(), v->end());
    g_br.focus = g_br.top = 0;
}

void OpenBrowser(Browse mode, int back) {
    g_br.mode = mode;
    g_br.back = back;
    menu::screen = kBrowseScreen;
    fs::path start = LastDir(mode);
    std::error_code ec;
    if (start.empty() && mode == Browse::Game && !g_game.empty()) {
        fs::path gp = app::PathFromUtf8(g_game);
        start = fs::is_directory(gp, ec) ? gp : gp.parent_path();
    }
    if (!start.empty() && fs::is_directory(start, ec)) LoadDir(start);
    else LoadPlaces();
}

void Chosen(Browse mode, const fs::path& path) {
    std::error_code ec;
    LastDir(mode) = fs::is_directory(path, ec) ? path : path.parent_path();
    switch (mode) {
    case Browse::Game:
        g_game_chosen = true;
        Probe(app::Utf8(path));
        menu::screen = kGameScreen;
        break;
    case Browse::Csv: {
        g_has_last = false;
        Start("Importing the roster...", [game = g_game, p = app::Utf8(path)] { return Import(game, p); });
        menu::screen = kRostersScreen;
        break;
    }
    case Browse::SaveFolder: {
        // a name that is not taken yet: roster-template.csv, roster-template-2.csv, ...
        fs::path out = path / "roster-template.csv";
        for (int n = 2; fs::exists(out, ec) && n < 1000; n++) out = path / ("roster-template-" + std::to_string(n) + ".csv");
        g_has_last = false;
        Start("Making the template...", [game = g_game, p = app::Utf8(out)] { return MakeTemplate(game, p); });
        menu::screen = kRostersScreen;
        break;
    }
    }
}

std::string Fit(ImFont* f, float px, std::string t, float w) {
    if (TextWidth(f, px, t) <= w) return t;
    while (!t.empty() && TextWidth(f, px, t + "...") > w) t.pop_back();
    return t + "...";
}

// the strip above the list: where the browser is, as a trail of folders; a click on one goes there
void Location(bool input) {
    const float x0 = 48, y = 100, h = 32, x1 = 568;
    c.dl->AddRectFilled(c.P(x0, y), c.P(x1, y + h), kSurface, c.S(6));
    c.dl->AddRect(c.P(x0, y), c.P(x1, y + h), kHairline, c.S(6), 0, c.S(1));
    if (g_br.places) {
        Eyebrow(x0 + 14, y + 9, "Places");
        return;
    }
    // the folders from the root down; as many of the last ones as fit, the current one last and brightest
    std::vector<std::pair<std::string, fs::path>> trail;
    for (fs::path p = g_br.dir;; p = p.parent_path()) {
        std::string name = app::Utf8(p.filename());
        if (name.empty()) name = app::Utf8(p);  // the root: C:\ or /
        trail.insert(trail.begin(), {name, p});
        if (p.parent_path().empty() || p.parent_path() == p) break;
    }
    const std::string sep = "  >  ";
    const float px = kBodyPx, room = x1 - x0 - 28;
    size_t first = trail.size() - 1;
    float used = TextWidth(g_medium, px, Fit(g_medium, px, trail.back().first, room));
    while (first > 0) {
        const float add = TextWidth(g_body, px, trail[first - 1].first + sep);
        if (used + add + TextWidth(g_body, px, "...  >  ") > room) break;
        used += add;
        first--;
    }
    float tx = x0 + 14;
    if (first > 0) {
        Text(g_body, px, tx, y + 6, kInkFaint, "..." + sep);
        tx += TextWidth(g_body, px, "..." + sep);
    }
    for (size_t i = first; i < trail.size(); i++) {
        const bool last = i + 1 == trail.size();
        const std::string name = last ? Fit(g_medium, px, trail[i].first, x1 - 14 - tx) : trail[i].first;
        ImFont* f = last ? g_medium : g_body;
        const float tw = TextWidth(f, px, name);
        const bool hover = input && !last && ImGui::IsMouseHoveringRect(c.P(tx - 4, y + 2), c.P(tx + tw + 4, y + h - 2), false);
        if (hover) c.dl->AddRectFilled(c.P(tx - 4, y + 4), c.P(tx + tw + 4, y + h - 4), Alpha(kInk, 0.08f), c.S(4));
        Text(f, px, tx, y + 6, last ? kInk : hover ? kInk : kInkFaint, name);
        tx += tw;
        if (!last) {
            Text(g_body, px, tx, y + 6, Alpha(kInkFaint, 0.7f), sep);
            tx += TextWidth(g_body, px, sep);
        }
        if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            const fs::path to = trail[i].second;
            LoadDir(to);
            return;
        }
    }
}

void BrowserScreen(app::Launcher& l, bool input) {
    static const char* kTitles[] = {"Choose Game", "Import Roster", "Save Template"};
    DrawTitle(kTitles[int(g_br.mode)], g_br.mode == Browse::Game ? "Home · Game" : "Home · Rosters");
    Location(input);  // first: a click there loads another folder before the list is counted
    const float x = 48, y0 = 146, row = 34, w = 520;
    const int rows = 9, n = int(g_br.entries.size());
    if (input && n > 0) {
        if (Key({ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp})) g_br.focus = (g_br.focus + n - 1) % n;
        if (Key({ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown})) g_br.focus = (g_br.focus + 1) % n;
        if (Key({ImGuiKey_PageUp, ImGuiKey_GamepadL1, ImGuiKey_LeftArrow, ImGuiKey_GamepadDpadLeft}))
            g_br.focus = std::max(0, g_br.focus - (rows - 1));
        if (Key({ImGuiKey_PageDown, ImGuiKey_GamepadR1, ImGuiKey_RightArrow, ImGuiKey_GamepadDpadRight}))
            g_br.focus = std::min(n - 1, g_br.focus + (rows - 1));
        if (KeyOnce({ImGuiKey_Home})) g_br.focus = 0;
        if (KeyOnce({ImGuiKey_End})) g_br.focus = n - 1;
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0) g_br.top = std::clamp(g_br.top - int(wheel * 3), 0, std::max(0, n - rows));
    }
    if (g_br.focus < g_br.top) g_br.top = g_br.focus;
    if (g_br.focus >= g_br.top + rows) g_br.top = g_br.focus - rows + 1;
    int chosen = -1;
    // the mouse first, so the whole list is drawn with one focus
    for (int i = g_br.top; input && i < std::min(n, g_br.top + rows); i++) {
        const float y = y0 + float(i - g_br.top) * row;
        if (!ImGui::IsMouseHoveringRect(c.P(x - 12, y - 2), c.P(x + w, y + row - 6), false)) continue;
        if (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0) g_br.focus = i;
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) g_br.focus = chosen = i;
    }
    for (int i = g_br.top; i < std::min(n, g_br.top + rows); i++) {
        const Entry& e = g_br.entries[size_t(i)];
        const float y = y0 + float(i - g_br.top) * row;
        const ImVec2 a = c.P(x - 12, y - 2), b = c.P(x + w, y + row - 6);
        const bool f = g_br.focus == i;
        if (f) {
            c.dl->AddRectFilled(a, b, kRaised, c.S(6));
            c.dl->AddRect(a, b, Alpha(kAccent, 0.25f), c.S(6), 0, c.S(1));
            c.dl->AddRectFilled(c.P(x - 12, y + 4), c.P(x - 8, y + row - 12), kAccent, c.S(2));
        }
        const ImU32 col = e.kind == Entry::Choose ? kAccent : f ? kInk : Alpha(kInk, 0.85f);
        // a small mark for the kind: folder tab, page, arrow
        const float ix = x + 2, iy = y + 5;
        if (e.kind == Entry::Folder || e.kind == Entry::Place) {
            c.dl->AddRectFilled(c.P(ix, iy + 4), c.P(ix + 24, iy + 20), col, c.S(2));
            c.dl->AddRectFilled(c.P(ix, iy), c.P(ix + 10, iy + 6), col, c.S(1));
        } else if (e.kind == Entry::File) {
            c.dl->AddRect(c.P(ix + 4, iy - 1), c.P(ix + 20, iy + 21), col, c.S(1), 0, c.S(2));
        } else if (e.kind == Entry::Up) {
            c.dl->AddTriangleFilled(c.P(ix + 12, iy - 1), c.P(ix + 2, iy + 12), c.P(ix + 22, iy + 12), col);
            c.dl->AddRectFilled(c.P(ix + 8, iy + 12), c.P(ix + 16, iy + 21), col);
        } else {
            c.dl->AddCircleFilled(c.P(ix + 12, iy + 10), c.S(9), col);
        }
        ImFont* font = e.kind == Entry::File || e.kind == Entry::Folder ? g_body : g_medium;
        Text(font, 18, x + 38, y + 3, col, Fit(font, 18, e.label, w - 44));
    }
    if (n > rows) {  // where the window is in the list
        const float h = rows * row - 8, bar = std::max(30.f, h * rows / n), at = (h - bar) * g_br.top / std::max(1, n - rows);
        c.dl->AddRectFilled(c.P(x + w + 8, y0), c.P(x + w + 14, y0 + h), kRaised, c.S(3));
        c.dl->AddRectFilled(c.P(x + w + 8, y0 + at), c.P(x + w + 14, y0 + at + bar), kAccent, c.S(3));
    }
    if (input && chosen < 0 && n > 0 && (KeyOnce({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_GamepadFaceDown}) || Clicked('A')))
        chosen = g_br.focus;

    std::vector<Line> lines;
    lines.push_back({g_br.places ? "Choose where to start." : app::Utf8(g_br.dir), kInk, true});
    lines.push_back({"White and Black (LB and RB), or Page Up and Page Down, move a page at a time."});
    if (!g_br.error.empty()) lines.push_back({g_br.error, kBad});
    lines.push_back({""});
    switch (g_br.mode) {
    case Browse::Game: lines.push_back({"Shown: folders, disc images (.iso, .xiso) and default.xbe. Choose an image, an xbe, or "
                                        "Use This Folder on a folder of extracted files."});
        break;
    case Browse::Csv: lines.push_back({"Shown: folders and CSV files. Choose your filled-in template."}); break;
    case Browse::SaveFolder: lines.push_back({"Open the folder to save in, then choose Save the Template Here. "
                                              "It is named roster-template.csv."});
        break;
    }
    if (n > 0 && (g_br.entries[size_t(g_br.focus)].kind == Entry::File || g_br.entries[size_t(g_br.focus)].kind == Entry::Folder))
        lines.push_back({""}), lines.push_back({g_br.entries[size_t(g_br.focus)].label});
    Panel(g_br.places ? "Places" : "This Folder", lines);
    if (g_br.places) DrawBar({{'A', "Enter", "Open"}, {'B', "Esc", "Back"}, {'Y', "F3", "System dialog"}});
    else DrawBar({{'A', "Enter", "Open"}, {'B', "Esc", "Up a folder"}, {'X', "F2", "Places"}, {'Y', "F3", "System dialog"}});

    if (chosen >= 0) {
        const Entry e = g_br.entries[size_t(chosen)];
        switch (e.kind) {
        case Entry::Choose:
        case Entry::File: Chosen(g_br.mode, e.path); break;
        case Entry::Up:
            if (e.path.empty() || e.path == g_br.dir) LoadPlaces();
            else LoadDir(e.path);
            break;
        case Entry::Folder:
        case Entry::Place: LoadDir(e.path); break;
        }
        return;
    }
    if (Back(input)) {
        // B: up a folder, from the top of a drive to the places, from the places out
        if (g_br.places) menu::screen = g_br.back;
        else if (g_br.dir.parent_path().empty() || g_br.dir.parent_path() == g_br.dir) LoadPlaces();
        else LoadDir(g_br.dir.parent_path());
    }
    if (input && (KeyOnce({ImGuiKey_GamepadFaceLeft, ImGuiKey_F2}) || Clicked('X'))) LoadPlaces();
    if (input && (KeyOnce({ImGuiKey_GamepadFaceUp, ImGuiKey_F3}) || Clicked('Y'))) {
        switch (g_br.mode) {
        case Browse::Game: g_pick = Pick::DiscImage, l.PickFile("Disc images and xbe", "iso;xiso;xbe"); break;
        case Browse::Csv: g_pick = Pick::Import, l.PickFile("CSV spreadsheet", "csv"); break;
        case Browse::SaveFolder: g_pick = Pick::Template, l.PickSaveFile("CSV spreadsheet", "csv"); break;
        }
    }
}

void GameScreen(app::Launcher&, bool input) {
    DrawTitle("Choose Game");
    std::vector<Item> items = {{"Browse..."}};
    const int chosen = Menu(g_focus[1], items, input);
    std::vector<Line> lines;
    if (g_focus[1] == 0)
        lines = {{"Find the game: a disc image (.iso or .xiso), a folder of its extracted files, or its default.xbe."}, {""}};
    for (Line& g : GameLines()) lines.push_back(g);
    Panel("Game", lines);
    DrawBar({{'A', "Enter", "Select"}, {'B', "Esc", "Back"}});
    if (chosen == 0) OpenBrowser(Browse::Game, kGameScreen);
    if (Back(input)) menu::screen = menu::kHome;
}

void RostersScreen(app::Launcher&, bool input) {
    DrawTitle("Rosters");
    std::vector<Item> items = {{"Make Template..."},
                               {"Import Roster..."},
                               {g_confirm_remove ? "Select Again to Confirm" : "Use Default Roster", g_roster_installed}};
    const int focus_before = g_focus[2];
    const int chosen = Menu(g_focus[2], items, input);
    if (g_focus[2] != focus_before) g_confirm_remove = false;
    std::vector<Line> lines;
    if (Busy()) {
        lines = {{g_working_what, kInk, true}};
    } else if (g_has_last) {
        lines.push_back({g_last.headline, g_last.ok ? kGood : kBad, true});
        for (const std::string& s : g_last.lines) lines.push_back({s});
    } else {
        switch (g_focus[2]) {
        case 0:
            lines = {{"Save a spreadsheet (CSV) of every player in the game, listed by school, number and position, "
                      "with their names blank."},
                     {""},
                     {"Fill in first_name and last_name. First names up to 10 letters, last names up to 12."}};
            break;
        case 1:
            lines = {{"Read a filled-in template and save it as the game's roster. The game loads it when it starts."},
                     {""},
                     {"Rows left blank keep the game's default. The current roster is backed up first."}};
            break;
        case 2:
            lines = {{"Remove the custom roster, so the game starts with its default one again."},
                     {""},
                     {"It is copied to the roster-backups folder first."}};
            break;
        default: break;
        }
    }
    lines.push_back({""});
    lines.push_back({"Your roster and names stay on this computer."});
    Panel("Rosters", lines);
    DrawBar({{'A', "Enter", "Select"}, {'B', "Esc", "Back"}});
    switch (chosen) {
    case 0: OpenBrowser(Browse::SaveFolder, kRostersScreen); break;
    case 1: OpenBrowser(Browse::Csv, kRostersScreen); break;
    case 2:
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

// the system's dialog (Y in the browser): its answer, a frame or more later
void TakePick(app::Launcher& l) {
    std::string path;
    if (!l.Picked(path)) return;
    const Pick pick = g_pick;
    g_pick = Pick::None;
    if (path.empty()) return;  // cancelled: still in the browser
    switch (pick) {
    case Pick::DiscImage: Chosen(Browse::Game, app::PathFromUtf8(path)); break;
    case Pick::Import: Chosen(Browse::Csv, app::PathFromUtf8(path)); break;
    case Pick::Template: {
        if (app::PathFromUtf8(path).extension().empty()) path += ".csv";
        LastDir(Browse::SaveFolder) = app::PathFromUtf8(path).parent_path();
        g_has_last = false;
        Start("Making the template...", [game = g_game, path] { return MakeTemplate(game, path); });
        menu::screen = kRostersScreen;
        break;
    }
    default: break;
    }
}


void Setup(app::Launcher&) {
    // where the game is: the one chosen before, else the assets folder beside the executable
    std::string where = app::Get().game;
    g_game_chosen = !where.empty();
    if (where.empty()) where = app::Utf8(app::AssetsDir());
    if (!where.empty()) Probe(where);
    else g_probe = {app::GameMatch::None, {}, "no game chosen"};
    g_roster_installed = roster::HasRosterSave(TitleDir());
}


// The menu, as the SDK draws it: Gridiron, Play's state, and Game and Rosters between Play and Settings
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
        m.play_enabled = [] { return g_probe.match != app::GameMatch::None || Busy(); };
        m.play_status = GameLines;
        m.play_extra = [] {
            std::vector<Line> l;
            if (g_roster_installed) l.push_back({"Custom roster installed."});
            return l;
        };
        m.play = [](app::Launcher& l) {
            // a game found only in the assets folder stays found that way; a chosen one is remembered
            app::Get().game = g_game_chosen ? g_game : std::string();
            l.Play();
        };
        m.items = {{"Game", nullptr, "Game", GameLines, [] { menu::screen = kGameScreen; }},
                   {"Rosters", GameReady, "Rosters",
                    [] {
                        std::vector<Line> lines = {{g_roster_installed ? "Custom roster installed." : "Default roster (no names).", kInk, true},
                                                   {""},
                                                   {"Give the players names from a spreadsheet you fill in."}};
                        if (!GameReady()) lines.push_back({"Choose the game first: the roster comes from it.", kBad});
                        return lines;
                    },
                    [] {
                        menu::screen = kRostersScreen;
                        g_has_last = false;
                    }}};
        m.setup = Setup;
        m.poll = [](app::Launcher& l) {
            if (g_probing.valid() && g_probing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                g_probe = g_probing.get();
                LOGR("launcher: %s: %s", g_game.c_str(), g_probe.what.c_str());
            }
            if (g_working.valid() && g_working.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                g_last = g_working.get();
                g_has_last = true;
                g_roster_installed = roster::HasRosterSave(TitleDir());
            }
            TakePick(l);
        };
        m.busy = [] { return Busy() || g_pick != Pick::None; };
        m.ready = GameReady;
        m.draw = [](app::Launcher& l, int screen, bool input) {
            switch (screen) {
            case kGameScreen: GameScreen(l, input); break;
            case kRostersScreen: RostersScreen(l, input); break;
            case kBrowseScreen: BrowserScreen(l, input); break;
            default: menu::screen = menu::kHome; break;
            }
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

}  // namespace launcher
