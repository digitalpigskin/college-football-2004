// The launcher's screens (docs/launcher.md): choose the game, make and import custom rosters, play.
// Drawn with ImGui's draw lists on a fixed 1280x720 canvas scaled to the window, in the manner of the
// game's own menus (grey field, red title band, condensed italic capitals, a button bar), with no logo
// or artwork of the game's. Pad, keyboard and mouse all work: up/down and A/Enter/click, B/Esc back.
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
#include <cctype>
#include <cfloat>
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
#include "roster/roster.h"

namespace launcher_fonts {  // res/fonts, SIL Open Font License 1.1; compiled in by CMakeLists.txt
extern const uint8_t BarlowCondensed_BoldItalic[];
extern const size_t BarlowCondensed_BoldItalic_size;
extern const uint8_t BarlowCondensed_SemiBoldItalic[];
extern const size_t BarlowCondensed_SemiBoldItalic_size;
}  // namespace launcher_fonts

extern bool g_show_fps;  // settings.toml show_fps (src/common/game_info.cpp)

namespace launcher {

namespace {

namespace fs = std::filesystem;

constexpr float kW = 1280, kH = 720;  // the canvas
constexpr float kTitlePx = 60, kMenuPx = 44, kBodyPx = 28, kSmallPx = 24;

// colours after the game's menus
constexpr ImU32 kFieldTop = IM_COL32(214, 217, 221, 255), kFieldBottom = IM_COL32(150, 154, 161, 255);
constexpr ImU32 kRedDark = IM_COL32(110, 14, 16, 255), kRedLight = IM_COL32(188, 34, 34, 255);
constexpr ImU32 kInk = IM_COL32(44, 46, 50, 255), kInkFaint = IM_COL32(128, 131, 137, 255);
constexpr ImU32 kFocusInk = IM_COL32(176, 24, 24, 255), kWhite = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 120), kBarTop = IM_COL32(62, 64, 68, 255), kBarBottom = IM_COL32(26, 27, 29, 255);
constexpr ImU32 kGood = IM_COL32(40, 140, 60, 255), kWarn = IM_COL32(200, 130, 20, 255), kBad = IM_COL32(180, 30, 30, 255);

ImFont* g_bold = nullptr;
ImFont* g_semi = nullptr;

// the canvas, placed in the window: scaled to fit, centred; the field and bars fill the whole window
struct Canvas {
    ImDrawList* dl = nullptr;
    ImVec2 origin{0, 0};
    float s = 1, win_w = kW, win_h = kH;
    ImVec2 P(float x, float y) const { return {origin.x + x * s, origin.y + y * s}; }
    float S(float v) const { return v * s; }
} c;

void Text(ImFont* f, float px, float x, float y, ImU32 col, const std::string& t, float wrap = 0, bool shadow = false) {
    if (shadow) c.dl->AddText(f, c.S(px), c.P(x + 2, y + 2), kShadow, t.c_str(), nullptr, c.S(wrap));
    c.dl->AddText(f, c.S(px), c.P(x, y), col, t.c_str(), nullptr, c.S(wrap));
}

float TextWidth(ImFont* f, float px, const std::string& t) { return f->CalcTextSizeA(px, FLT_MAX, 0, t.c_str()).x; }

// lines of text wrapped to a width, in canvas units
float WrappedHeight(ImFont* f, float px, const std::string& t, float wrap) {
    return f->CalcTextSizeA(px, FLT_MAX, wrap, t.c_str()).y;
}

std::string Upper(std::string s) {
    for (char& ch : s) ch = char(std::toupper(uint8_t(ch)));
    return s;
}

// ---- state ----

enum class Screen { Main, Game, Rosters, Browse, Settings, Graphics };
enum class Pick { None, DiscImage, Template, Import };

struct Job {  // a slow step (reading the disc, writing a roster) off the window's thread
    bool ok = false;
    std::string headline;
    std::vector<std::string> lines;
};

Screen g_screen = Screen::Main;
int g_focus[5] = {0, 0, 0, 0, 0};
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

// ---- input ----

bool Key(std::initializer_list<ImGuiKey> keys) {
    for (ImGuiKey k : keys)
        if (ImGui::IsKeyPressed(k, true)) return true;
    return false;
}
bool KeyOnce(std::initializer_list<ImGuiKey> keys) {
    for (ImGuiKey k : keys)
        if (ImGui::IsKeyPressed(k, false)) return true;
    return false;
}

// ---- drawing ----

void DrawField() {
    ImVec2 a{0, 0}, b{c.win_w, c.win_h};
    c.dl->AddRectFilledMultiColor(a, b, kFieldTop, kFieldTop, kFieldBottom, kFieldBottom);
    // faint diagonal bands across the right of the field
    for (int i = 0; i < 7; i++) {
        float x = 700 + i * 110.f;
        ImVec2 q[4] = {c.P(x, 0), c.P(x + 46, 0), c.P(x + 46 - 260, kH), c.P(x - 260, kH)};
        c.dl->AddConvexPolyFilled(q, 4, IM_COL32(255, 255, 255, 18));
    }
    // top strip and the title band, its right end cut on a slant
    c.dl->AddRectFilled({0, 0}, {c.win_w, c.P(0, 22).y}, IM_COL32(38, 39, 42, 255));
    ImVec2 band[4] = {{0, c.P(0, 40).y}, c.P(860, 40), c.P(828, 104), {0, c.P(0, 104).y}};
    c.dl->AddConvexPolyFilled(band, 4, kRedDark);
    c.dl->AddRectFilledMultiColor({0, c.P(0, 40).y}, c.P(820, 104), kRedDark, kRedLight, kRedLight, kRedDark);
    c.dl->AddLine({0, c.P(0, 41).y}, c.P(858, 41), IM_COL32(255, 255, 255, 70), c.S(2));
    c.dl->AddLine({0, c.P(0, 104).y}, c.P(828, 104), IM_COL32(40, 0, 0, 160), c.S(3));
}

void DrawTitle(const std::string& title) {
    Text(g_bold, kTitlePx, 64, 42, kWhite, Upper(title), 0, true);
    const std::string tag = "COLLEGE FOOTBALL 2004  RECOMP";
    Text(g_bold, kSmallPx, kW - 64 - TextWidth(g_bold, kSmallPx, tag), 62, IM_COL32(70, 72, 78, 255), tag);
}

struct Hint {
    const char* button;  // A or B
    const char* label;
};

// a click on a hint in the bar presses that button: kept here and seen by the next frame's input
char g_click_next = 0, g_click = 0;
bool Clicked(char button) { return g_click == button; }

void DrawBar(std::initializer_list<Hint> hints, const std::string& left = {}) {
    const float top = c.P(0, 652).y;
    c.dl->AddRectFilledMultiColor({0, top}, {c.win_w, c.win_h}, kBarTop, kBarTop, kBarBottom, kBarBottom);
    c.dl->AddLine({0, top}, {c.win_w, top}, IM_COL32(255, 255, 255, 60), c.S(1.5f));
    if (!left.empty()) Text(g_semi, kSmallPx, 64, 670, IM_COL32(200, 202, 206, 255), left);
    float x = kW - 64;
    for (auto it = std::rbegin(hints); it != std::rend(hints); ++it) {
        const float label_w = TextWidth(g_bold, kBodyPx, it->label), right = x;
        x -= label_w + 30;
        const char b = it->button[0];
        const ImVec2 ha = c.P(x - 6, 660), hb = c.P(right + 8, 712);
        if (ImGui::IsMouseHoveringRect(ha, hb, false)) {
            c.dl->AddRectFilled(ha, hb, IM_COL32(255, 255, 255, 36), c.S(8));
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) g_click_next = b;
        }
        Text(g_bold, kBodyPx, x + 30, 668, kWhite, it->label);
        const ImU32 col = b == 'A' ? IM_COL32(60, 170, 60, 255) : b == 'B' ? IM_COL32(200, 40, 40, 255)
                        : b == 'X' ? IM_COL32(40, 100, 200, 255) : IM_COL32(210, 170, 20, 255);
        c.dl->AddCircleFilled(c.P(x + 12, 686), c.S(13), col);
        c.dl->AddCircle(c.P(x + 12, 686), c.S(13), IM_COL32(255, 255, 255, 120), 0, c.S(1.5f));
        Text(g_bold, kSmallPx, x + 12 - TextWidth(g_bold, kSmallPx, it->button) / 2, 673, kWhite, it->button);
        x -= 34;
    }
}

struct Item {
    std::string label;
    bool enabled = true;
};

// a vertical menu at the left; returns the item chosen this frame, or -1
int Menu(int& focus, const std::vector<Item>& items, bool input) {
    const float x = 64, y0 = 150, step = 64, w = 500, h = 54;
    if (input) {
        auto move = [&](int d) {
            for (size_t n = 0; n < items.size(); n++) {
                focus = int((focus + d + int(items.size())) % int(items.size()));
                if (items[size_t(focus)].enabled) break;
            }
        };
        if (Key({ImGuiKey_UpArrow, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadLStickUp})) move(-1);
        if (Key({ImGuiKey_DownArrow, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickDown})) move(1);
    }
    if (!items[size_t(focus)].enabled)
        for (size_t i = 0; i < items.size(); i++)
            if (items[i].enabled) {
                focus = int(i);
                break;
            }
    int chosen = -1;
    // the mouse first, so the whole menu is drawn with one focus
    for (size_t i = 0; input && i < items.size(); i++) {
        const float y = y0 + float(i) * step;
        if (!items[i].enabled || !ImGui::IsMouseHoveringRect(c.P(x - 12, y - 4), c.P(x + w, y + h - 4), false)) continue;
        if (ImGui::GetIO().MouseDelta.x != 0 || ImGui::GetIO().MouseDelta.y != 0) focus = int(i);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) focus = chosen = int(i);
    }
    for (size_t i = 0; i < items.size(); i++) {
        const float y = y0 + float(i) * step;
        const ImVec2 a = c.P(x - 12, y - 4), b = c.P(x + w, y + h - 4);
        const bool f = focus == int(i);
        if (f) {
            c.dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 170), c.S(h / 2));
            c.dl->AddRect(a, b, IM_COL32(255, 255, 255, 230), c.S(h / 2), 0, c.S(1.5f));
            const ImVec2 t0 = c.P(x - 34, y + 10), t1 = c.P(x - 34, y + 36), t2 = c.P(x - 18, y + 23);
            c.dl->AddTriangleFilled(t0, t1, t2, kFocusInk);
        }
        const ImU32 col = !items[i].enabled ? kInkFaint : f ? kFocusInk : kInk;
        Text(g_bold, kMenuPx, x + 14, y, col, Upper(items[i].label));
    }
    if (input && chosen < 0 && (KeyOnce({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_GamepadFaceDown}) || Clicked('A')))
        chosen = focus;
    if (chosen >= 0 && !items[size_t(chosen)].enabled) chosen = -1;
    return chosen;
}

bool Back(bool input) { return input && (KeyOnce({ImGuiKey_Escape, ImGuiKey_Backspace, ImGuiKey_GamepadFaceRight}) || Clicked('B')); }

// the panel at the right: a red heading strip and text lines
struct Line {
    std::string text;
    ImU32 col = kInk;
    bool bold = false;
};

void Panel(const std::string& heading, const std::vector<Line>& lines) {
    const float x = 610, y = 146, w = 606, h = 480, pad = 24;
    c.dl->AddRectFilled(c.P(x + 6, y + 6), c.P(x + w + 6, y + h + 6), IM_COL32(0, 0, 0, 40), c.S(6));
    c.dl->AddRectFilled(c.P(x, y), c.P(x + w, y + h), IM_COL32(245, 246, 248, 215), c.S(6));
    c.dl->AddRectFilledMultiColor(c.P(x, y), c.P(x + w, y + 50), kRedDark, kRedLight, kRedLight, kRedDark);
    c.dl->AddRect(c.P(x, y), c.P(x + w, y + h), IM_COL32(255, 255, 255, 200), c.S(6), 0, c.S(1.5f));
    Text(g_bold, kBodyPx + 4, x + pad, y + 8, kWhite, Upper(heading), 0, true);
    float ty = y + 50 + pad;
    for (const Line& l : lines) {
        if (l.text.empty()) {
            ty += 12;
            continue;
        }
        ImFont* f = l.bold ? g_bold : g_semi;
        const float px = l.bold ? kBodyPx + 2 : kBodyPx - 2;
        const float lh = WrappedHeight(f, px, l.text, w - 2 * pad);
        if (ty + lh > y + h - pad) {
            Text(g_semi, kBodyPx - 2, x + pad, ty, kInkFaint, "...");
            break;
        }
        Text(f, px, x + pad, ty, l.col, l.text, w - 2 * pad);
        ty += lh + 4;
    }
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

// ---- screens ----

bool D3D12Chosen() { return app::Get().renderer == "d3d12"; }

std::string RendererLine() { return std::string("Renderer: ") + (D3D12Chosen() ? "Direct3D 12" : "Vulkan"); }

std::string FpsLine() { return std::string("Frame rate counter: ") + (g_show_fps ? "On" : "Off"); }

bool Locked30() { return app::Get().frame_lock == 30; }

std::string LockLine() { return std::string("Frame rate: ") + (Locked30() ? "30" : "60"); }

// Settings are written to settings.toml as soon as one changes, so a change holds however the launcher is left
// (Play, Quit or closing the window). The host reads them when the game starts, so they apply from the next Play.
void SaveNow(const char* what) {
    app::Save();
    LOGR("launcher: %s, saved", what);
}

// the next value after cur in a list, wrapping; a value not in the list goes to the list's fallback
uint32_t NextOf(const std::vector<uint32_t>& list, uint32_t cur, uint32_t fallback) {
    for (size_t i = 0; i < list.size(); i++)
        if (list[i] == cur) return list[(i + 1) % list.size()];
    return fallback;
}

const std::vector<uint32_t> kScales = {50, 75, 100, 125, 150, 200};
const std::vector<uint32_t> kMsaa = {0, 2, 4, 8};
const std::vector<uint32_t> kAniso = {0, 2, 4, 8, 16};

std::string DisplayName() {
    switch (app::Get().display_mode) {
    case app::DisplayMode::Fullscreen: return "Fullscreen";
    case app::DisplayMode::Windowed: return "Window";
    default: return "Borderless";
    }
}
std::string DisplayLine() { return "Display: " + DisplayName(); }
// the size the game is drawn at for a render scale: the output's pixel height times the scale, at the shape of the
// picture the game draws (16:9 at full width on a widescreen output, else 4:3), rounded to even as the renderer does
std::string ScaleSize(uint32_t percent) {
    app::Mode px = app::OutputPixels();
    uint32_t h = uint32_t(px.height * (percent / 100.0f) + 0.5f) & ~1u;
    float aspect = app::Widescreen() ? 16.0f / 9.0f : 4.0f / 3.0f;
    uint32_t w = uint32_t(h * aspect + 0.5f) & ~1u;
    return std::to_string(w) + " x " + std::to_string(h);
}
std::string ScaleName(uint32_t percent) { return std::to_string(percent) + "% (" + ScaleSize(percent) + ")"; }
std::string ScaleLine() { return "Render scale: " + ScaleName(app::Get().render_percent); }
// aspect_ratio: auto follows the output (16:9 on one 3:2 or wider, else 4:3); 16:9 and 4:3 set it. Other values
// from the settings file (16:10, 21:9, 32:9) are shown as they are, and the next select goes back to Auto.
std::string ShapeName() {
    const std::string& a = app::Get().aspect_ratio;
    if (a == "auto") return std::string("Auto (") + (app::Widescreen() ? "16:9" : "4:3") + ")";
    return a;
}
std::string ShapeLine() { return "Picture shape: " + ShapeName(); }
void NextShape() {
    std::string& a = app::Get().aspect_ratio;
    a = a == "auto" ? "16:9" : a == "16:9" ? "4:3" : "auto";
}
std::string MsaaName() { uint32_t m = app::Get().msaa; return m >= 2 ? std::to_string(m) + "x MSAA" : "Off"; }
std::string MsaaLine() { return "Anti-aliasing: " + MsaaName(); }
std::string AnisoName() { uint32_t a = app::Get().aniso; return a >= 2 ? std::to_string(a) + "x" : "Game default"; }
std::string AnisoLine() { return "Texture filtering: " + AnisoName(); }
std::string VsyncLine() { return std::string("V-sync: ") + (app::Get().vsync ? "On" : "Off"); }

const Line kSavedNote{"Saved as soon as you change it, and used from the next Play."};

// Display mode, render scale, anti-aliasing, texture filtering and v-sync: the host's display settings.
void GraphicsScreen(app::Launcher&, bool input) {
    DrawTitle("Graphics");
    app::Settings& st = app::Get();
    std::vector<Item> items = {{DisplayLine()}, {ShapeLine()}, {ScaleLine()}, {MsaaLine()}, {AnisoLine()}, {VsyncLine()}, {"Back"}};
    enum { kDisplay, kShape, kScale, kMsaaRow, kAnisoRow, kVsync, kBack };
    const int chosen = Menu(g_focus[4], items, input);
    switch (g_focus[4]) {
    case kDisplay:
        Panel("Display", {{DisplayName(), kInk, true}, {""},
                          {"Select to switch between Borderless, Fullscreen and Window."}, {""},
                          {"Borderless fills the screen in a window without edges and switches away quickly. "
                           "Fullscreen takes over the display. Window opens a resizable window."}, {""}, kSavedNote});
        break;
    case kShape:
        Panel("Picture Shape", {{ShapeName() + (st.aspect_ratio == "auto" ? " (default)" : ""), kInk, true}, {""},
                                {"Select to step through Auto, 16:9 and 4:3."}, {""},
                                {"Auto plays widescreen on a widescreen display and 4:3 on an older, squarer one. "
                                 "4:3 is the original framing, with bars at the sides. 16:9 plays widescreen on any "
                                 "display, with bars above and below on a squarer one."},
                                {""}, kSavedNote});
        break;
    case kScale:
        Panel("Render Scale", {{ScaleName(st.render_percent) + (st.render_percent == 100 ? " (default)" : ""), kInk, true}, {""},
                               {"Select to step through 50% to 200%."}, {""},
                               {"The game is drawn at this size, a share of your screen's height. 100% matches your "
                                "display. Higher is sharper and costs more of the graphics card; lower is faster."},
                               {""}, kSavedNote});
        break;
    case kMsaaRow:
        Panel("Anti-aliasing", {{MsaaName() + (st.msaa < 2 ? " (default)" : ""), kInk, true}, {""},
                                {"Select to step through Off, 2x, 4x and 8x."}, {""},
                                {"Smooths jagged edges and keeps thin, distant yard lines from breaking up. "
                                 "4x is a good balance; 8x costs more. Off is the original look."},
                                {""}, kSavedNote});
        break;
    case kAnisoRow:
        Panel("Texture Filtering", {{AnisoName() + (st.aniso < 2 ? " (default)" : ""), kInk, true}, {""},
                                    {"Select to step through Game default, 2x, 4x, 8x and 16x."}, {""},
                                    {"Sharpens textures seen at a low angle, such as the turf and the yard lines "
                                     "far down the field. It costs very little. Game default keeps the game's own "
                                     "filtering."},
                                    {""}, kSavedNote});
        break;
    case kVsync:
        Panel("V-sync", {{st.vsync ? "On (default)" : "Off", kInk, true}, {""},
                         {"Select to turn v-sync on or off."}, {""},
                         {"On shows each frame in step with your display, so the picture never tears. Off can "
                          "tear, for a little less input delay."},
                         {""}, kSavedNote});
        break;
    default: Panel("Back", {{"Return to Settings."}}); break;
    }
    DrawBar({{"A", "SELECT"}, {"B", "BACK"}});
    switch (chosen) {
    case kDisplay:
        st.display_mode = st.display_mode == app::DisplayMode::Borderless ? app::DisplayMode::Fullscreen
                          : st.display_mode == app::DisplayMode::Fullscreen ? app::DisplayMode::Windowed
                                                                            : app::DisplayMode::Borderless;
        SaveNow(("display " + DisplayName()).c_str());
        break;
    case kScale: st.render_percent = NextOf(kScales, st.render_percent, 100); SaveNow(ScaleLine().c_str()); break;
    case kMsaaRow: st.msaa = NextOf(kMsaa, st.msaa, 0); SaveNow(MsaaLine().c_str()); break;
    case kAnisoRow: st.aniso = NextOf(kAniso, st.aniso, 0); SaveNow(AnisoLine().c_str()); break;
    case kVsync: st.vsync = !st.vsync; SaveNow(VsyncLine().c_str()); break;
    case kShape: NextShape(); SaveNow(ShapeLine().c_str()); break;
    default: break;
    }
    if (chosen == kBack || Back(input)) g_screen = Screen::Settings;
}

// The renderer (Windows only: Vulkan, the default, or Direct3D 12), the graphics screen, the frame rate (60, or
// locked to 30 by showing every second frame) and the frame rate counter.
void SettingsScreen(app::Launcher&, bool input) {
    DrawTitle("Settings");
    std::vector<Item> items;
#if defined(_WIN32)
    const int kRenderer = int(items.size());
    items.push_back({RendererLine()});
#else
    const int kRenderer = -2;  // never a menu index, nor Menu's -1 for "nothing chosen"
#endif
    const int kGraphics = int(items.size());
    items.push_back({"Graphics"});
    const int kLock = int(items.size());
    items.push_back({LockLine()});
    const int kFps = int(items.size());
    items.push_back({FpsLine()});
    const int kBack = int(items.size());
    items.push_back({"Back"});
    const int chosen = Menu(g_focus[3], items, input);
    if (g_focus[3] == kRenderer)
        Panel("Renderer", {{D3D12Chosen() ? "Direct3D 12" : "Vulkan (default)", kInk, true},
                           {""},
                           {"Select to switch between Vulkan and Direct3D 12."},
                           {""},
                           {"Vulkan is the tested renderer. Direct3D 12 still lacks some of its fixes, so a few "
                            "scenes can look different. HDR output works only with Direct3D 12."},
                           {""},
                           {"Saved as soon as you change it and used from the next Play. If the chosen renderer "
                            "can't start, the game uses the other one."}});
    else if (g_focus[3] == kGraphics)
        Panel("Graphics", {{"Display, resolution, anti-aliasing, texture filtering and v-sync."}, {""},
                           {DisplayLine(), kInk, true}, {ShapeLine(), kInk, true}, {ScaleLine(), kInk, true}, {MsaaLine(), kInk, true},
                           {AnisoLine(), kInk, true}, {VsyncLine(), kInk, true}});
    else if (g_focus[3] == kLock)
        Panel("Frame Rate", {{Locked30() ? "30" : "60 (default)", kInk, true},
                             {""},
                             {"Select to switch between 60 and 30 frames a second."},
                             {""},
                             {"At 30 the game still runs at full speed and only every second frame is drawn, "
                              "which halves the work for the graphics card. Use it if the game can't hold 60 "
                              "at your resolution."},
                             {""},
                             kSavedNote});
    else if (g_focus[3] == kFps)
        Panel("Frame Rate Counter", {{g_show_fps ? "On" : "Off (default)", kInk, true},
                                     {""},
                                     {"Select to show or hide a small frame rate readout in the top right corner "
                                      "of the game."},
                                     {""},
                                     kSavedNote});
    else
        Panel("Back", {{"Return to the main menu."}});
    DrawBar({{"A", "SELECT"}, {"B", "BACK"}});
    if (chosen == kRenderer) {
        app::Get().renderer = D3D12Chosen() ? "vulkan" : "d3d12";
        SaveNow(("renderer " + app::Get().renderer).c_str());
    } else if (chosen == kGraphics) {
        g_screen = Screen::Graphics;
    } else if (chosen == kLock) {
        app::Get().frame_lock = Locked30() ? 60 : 30;
        SaveNow(LockLine().c_str());
    } else if (chosen == kFps) {
        g_show_fps = !g_show_fps;
        SaveNow(FpsLine().c_str());
    }
    if (chosen == kBack || Back(input)) g_screen = Screen::Main;
}

void MainScreen(app::Launcher& l, bool input) {
    DrawTitle("Main Menu");
    std::vector<Item> items = {{"Play", g_probe.match != app::GameMatch::None || Busy()}, {"Game"}, {"Rosters", GameReady()}};
    const int kSettings = int(items.size());
    items.push_back({"Settings"});
    const int kQuit = int(items.size());
    items.push_back({"Quit"});
    const int chosen = Menu(g_focus[0], items, input);
    if (g_focus[0] == kSettings) {
#if defined(_WIN32)
        Panel("Settings", {{"Renderer, graphics, frame rate and the frame rate counter."}, {""}, {RendererLine(), kInk, true}, {DisplayLine(), kInk, true}, {ShapeLine(), kInk, true}, {ScaleLine(), kInk, true}, {MsaaLine(), kInk, true}, {AnisoLine(), kInk, true}, {VsyncLine(), kInk, true}, {LockLine(), kInk, true}, {FpsLine(), kInk, true}});
#else
        Panel("Settings", {{"Graphics, frame rate and the frame rate counter."}, {""}, {DisplayLine(), kInk, true}, {ShapeLine(), kInk, true}, {ScaleLine(), kInk, true}, {MsaaLine(), kInk, true}, {AnisoLine(), kInk, true}, {VsyncLine(), kInk, true}, {LockLine(), kInk, true}, {FpsLine(), kInk, true}});
#endif
    } else if (g_focus[0] == kQuit) {
        Panel("Quit", {{"Close without starting the game."}});
    } else switch (g_focus[0]) {
    case 0: {
        std::vector<Line> lines = GameLines();
        lines.insert(lines.begin(), {"Start the game.", kInk});
        lines.insert(lines.begin() + 1, {""});
        if (g_roster_installed) lines.push_back({""}), lines.push_back({"Custom roster installed.", kInk, true});
        Panel("Play", lines);
        break;
    }
    case 1: Panel("Game", GameLines()); break;
    case 2: {
        std::vector<Line> lines = {{"Give the players names.", kInk},
                                   {""},
                                   {g_roster_installed ? "Custom roster installed." : "Default roster (no names).", kInk, true}};
        if (!GameReady()) lines.push_back({"Choose the game first: the roster comes from it.", kBad});
        Panel("Rosters", lines);
        break;
    }
    default: break;
    }
    DrawBar({{"A", "SELECT"}});
    if (chosen == kSettings) {
        g_screen = Screen::Settings;
        return;
    }
    if (chosen == kQuit) {
        l.Quit();
        return;
    }
    switch (chosen) {
    case 0:
        // a game found only in the assets folder stays found that way; a chosen one is remembered
        app::Get().game = g_game_chosen ? g_game : std::string();
        l.Play();
        break;
    case 1: g_screen = Screen::Game; break;
    case 2:
        g_screen = Screen::Rosters;
        g_has_last = false;
        break;
    default: break;
    }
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
    Screen back = Screen::Main;  // where B leaves to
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
        add("Game's Folder", fs::is_directory(gp, ec) ? gp : gp.parent_path());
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

void OpenBrowser(Browse mode, Screen back) {
    g_br.mode = mode;
    g_br.back = back;
    g_screen = Screen::Browse;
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
        g_screen = Screen::Game;
        break;
    case Browse::Csv: {
        g_has_last = false;
        Start("Importing the roster...", [game = g_game, p = app::Utf8(path)] { return Import(game, p); });
        g_screen = Screen::Rosters;
        break;
    }
    case Browse::SaveFolder: {
        // a name that is not taken yet: roster-template.csv, roster-template-2.csv, ...
        fs::path out = path / "roster-template.csv";
        for (int n = 2; fs::exists(out, ec) && n < 1000; n++) out = path / ("roster-template-" + std::to_string(n) + ".csv");
        g_has_last = false;
        Start("Making the template...", [game = g_game, p = app::Utf8(out)] { return MakeTemplate(game, p); });
        g_screen = Screen::Rosters;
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
    const float x0 = 52, y = 116, h = 36, x1 = 596;
    c.dl->AddRectFilled(c.P(x0, y), c.P(x1, y + h), IM_COL32(36, 38, 42, 215), c.S(6));
    if (g_br.places) {
        Text(g_bold, kBodyPx - 2, x0 + 14, y + 3, kWhite, "PLACES");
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
    const float px = kBodyPx - 2, room = x1 - x0 - 28;
    size_t first = trail.size() - 1;
    float used = TextWidth(g_bold, px, Fit(g_bold, px, trail.back().first, room));
    while (first > 0) {
        const float add = TextWidth(g_semi, px, trail[first - 1].first + sep);
        if (used + add + TextWidth(g_semi, px, "...  >  ") > room) break;
        used += add;
        first--;
    }
    float tx = x0 + 14;
    if (first > 0) {
        Text(g_semi, px, tx, y + 3, IM_COL32(170, 172, 178, 255), "..." + sep);
        tx += TextWidth(g_semi, px, "..." + sep);
    }
    for (size_t i = first; i < trail.size(); i++) {
        const bool last = i + 1 == trail.size();
        const std::string name = last ? Fit(g_bold, px, trail[i].first, x1 - 14 - tx) : trail[i].first;
        ImFont* f = last ? g_bold : g_semi;
        const float tw = TextWidth(f, px, name);
        const bool hover = input && !last && ImGui::IsMouseHoveringRect(c.P(tx - 4, y + 2), c.P(tx + tw + 4, y + h - 2), false);
        if (hover) c.dl->AddRectFilled(c.P(tx - 4, y + 4), c.P(tx + tw + 4, y + h - 4), IM_COL32(255, 255, 255, 40), c.S(4));
        Text(f, px, tx, y + 3, last ? kWhite : hover ? kWhite : IM_COL32(190, 192, 198, 255), name);
        tx += tw;
        if (!last) {
            Text(g_semi, px, tx, y + 3, IM_COL32(140, 142, 148, 255), sep);
            tx += TextWidth(g_semi, px, sep);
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
    DrawTitle(kTitles[int(g_br.mode)]);
    Location(input);  // first: a click there loads another folder before the list is counted
    const float x = 64, y0 = 164, row = 40, w = 520;
    const int rows = 11, n = int(g_br.entries.size());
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
            c.dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, 170), c.S(17));
            c.dl->AddRect(a, b, IM_COL32(255, 255, 255, 230), c.S(17), 0, c.S(1.5f));
        }
        const ImU32 col = f ? kFocusInk : e.kind == Entry::Choose ? IM_COL32(30, 110, 50, 255) : kInk;
        // a small mark for the kind: folder tab, page, arrow
        const float ix = x + 2, iy = y + 8;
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
        ImFont* font = e.kind == Entry::File || e.kind == Entry::Folder ? g_semi : g_bold;
        Text(font, kBodyPx, x + 38, y, col, Fit(font, kBodyPx, e.kind == Entry::Choose || e.kind == Entry::Up ? Upper(e.label) : e.label, w - 44));
    }
    if (n > rows) {  // where the window is in the list
        const float h = rows * row - 8, bar = std::max(30.f, h * rows / n), at = (h - bar) * g_br.top / std::max(1, n - rows);
        c.dl->AddRectFilled(c.P(x + w + 8, y0), c.P(x + w + 14, y0 + h), IM_COL32(0, 0, 0, 40), c.S(3));
        c.dl->AddRectFilled(c.P(x + w + 8, y0 + at), c.P(x + w + 14, y0 + at + bar), kRedLight, c.S(3));
    }
    if (input && chosen < 0 && n > 0 && (KeyOnce({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space, ImGuiKey_GamepadFaceDown}) || Clicked('A')))
        chosen = g_br.focus;

    std::vector<Line> lines;
    lines.push_back({g_br.places ? "Choose where to start." : app::Utf8(g_br.dir), kInk, true});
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
    if (g_br.places) DrawBar({{"A", "OPEN"}, {"B", "BACK"}, {"Y", "SYSTEM DIALOG"}}, "LB / RB: page up / down");
    else DrawBar({{"A", "OPEN"}, {"B", "UP A FOLDER"}, {"X", "PLACES"}, {"Y", "SYSTEM DIALOG"}}, "LB / RB: page up / down");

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
        if (g_br.places) g_screen = g_br.back;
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
    std::vector<Item> items = {{"Browse..."}, {"Back"}};
    const int chosen = Menu(g_focus[1], items, input);
    std::vector<Line> lines;
    if (g_focus[1] == 0)
        lines = {{"Find the game: a disc image (.iso or .xiso), a folder of its extracted files, or its default.xbe."}, {""}};
    for (Line& g : GameLines()) lines.push_back(g);
    Panel("Game", lines);
    DrawBar({{"A", "SELECT"}, {"B", "BACK"}});
    if (chosen == 0) OpenBrowser(Browse::Game, Screen::Game);
    if (chosen == 1 || Back(input)) g_screen = Screen::Main;
}

void RostersScreen(app::Launcher&, bool input) {
    DrawTitle("Rosters");
    std::vector<Item> items = {{"Make Template..."},
                               {"Import Roster..."},
                               {g_confirm_remove ? "Select Again to Confirm" : "Use Default Roster", g_roster_installed},
                               {"Back"}};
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
        default: lines = {{g_roster_installed ? "Custom roster installed." : "Default roster (no names).", kInk, true}};
        }
    }
    Panel("Rosters", lines);
    DrawBar({{"A", "SELECT"}, {"B", "BACK"}}, "Your roster and names stay on this computer.");
    switch (chosen) {
    case 0: OpenBrowser(Browse::SaveFolder, Screen::Rosters); break;
    case 1: OpenBrowser(Browse::Csv, Screen::Rosters); break;
    case 2:
        if (!g_confirm_remove) {
            g_confirm_remove = true;
        } else {
            g_confirm_remove = false;
            Start("Restoring the default roster...", [] { return Remove(); });
        }
        break;
    case 3: g_screen = Screen::Main; break;
    default: break;
    }
    if (Back(input)) g_screen = Screen::Main, g_confirm_remove = false;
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
        g_screen = Screen::Rosters;
        break;
    }
    default: break;
    }
}

void Setup(app::Launcher& l) {
    ImGuiIO& io = ImGui::GetIO();
    // fonts rasterised at the size they are first drawn at; text is scaled from there as the window changes
    const float px = std::max(1.0f, l.height / kH);
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    // Barlow's Latin (accented letters in folder and file names); other scripts show as '?'
    static const ImWchar kRanges[] = {0x0020, 0x024F, 0x2000, 0x206F, 0x20AC, 0x20AC, 0};
    cfg.GlyphRanges = kRanges;
    g_bold = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(launcher_fonts::BarlowCondensed_BoldItalic),
                                            int(launcher_fonts::BarlowCondensed_BoldItalic_size), kTitlePx * px, &cfg);
    g_semi = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(launcher_fonts::BarlowCondensed_SemiBoldItalic),
                                            int(launcher_fonts::BarlowCondensed_SemiBoldItalic_size), kBodyPx * px, &cfg);
    if (!g_bold || !g_semi) {
        LOGW("launcher: fonts failed to load; using ImGui's");
        g_bold = g_semi = io.Fonts->AddFontDefault();
    }
    // where the game is: the one chosen before, else the assets folder beside the executable
    std::string where = app::Get().game;
    g_game_chosen = !where.empty();
    if (where.empty()) where = app::Utf8(app::AssetsDir());
    if (!where.empty()) Probe(where);
    else g_probe = {app::GameMatch::None, {}, "no game chosen"};
    g_roster_installed = roster::HasRosterSave(TitleDir());
}

}  // namespace

bool Wanted() {
    for (const char* v : {"NCAA_HEADLESS", "NCAA_AUTOSTART", "NCAA_STEP"})
        if (const char* s = std::getenv(v); s && *s) return false;
    return true;
}

void Frame(app::Launcher& l) {
    if (l.setup) {
        Setup(l);
        return;
    }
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

    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("##launcher", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus);
    c.dl = ImGui::GetWindowDrawList();
    c.win_w = io.DisplaySize.x, c.win_h = io.DisplaySize.y;
    c.s = std::min(c.win_w / kW, c.win_h / kH);
    c.origin = {(c.win_w - kW * c.s) / 2, (c.win_h - kH * c.s) / 2};

    const bool input = !Busy() && g_pick == Pick::None;
    g_click = input ? g_click_next : 0;
    g_click_next = 0;
    DrawField();
    switch (g_screen) {
    case Screen::Main: MainScreen(l, input); break;
    case Screen::Graphics: GraphicsScreen(l, input); break;
    case Screen::Game: GameScreen(l, input); break;
    case Screen::Rosters: RostersScreen(l, input); break;
    case Screen::Browse: BrowserScreen(l, input); break;
    case Screen::Settings: SettingsScreen(l, input); break;
    }
    ImGui::End();
}

}  // namespace launcher

