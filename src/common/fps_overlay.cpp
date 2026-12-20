// settings.toml show_fps: a small frame rate readout in the top right corner of the game picture. Off by default.
// The renderers count presents over half a second and hand the rate to GameInfo::ui each frame.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "imgui.h"

#include "app/app.h"
#include "common/main_menu.h"
#include "launcher/launcher.h"

#include "menu/menu.h"  // menu_fonts: the SDK's Barlow faces (sdk/res/fonts, SIL Open Font License 1.1)

extern bool g_show_fps;  // game_info.cpp

namespace {
ImFont* g_font = nullptr;
constexpr float kBakePx = 48.0f;  // drawn smaller than this, so the glyphs are only ever scaled down
}  // namespace

// GameInfo::window: the overlay's ImGui context exists and no renderer has built its font texture yet.
// ImGui's own font goes in first, so it stays the default for every other panel.
void SetupOverlay(void*) {
    if (!ImGui::GetCurrentContext()) return;
    ImGuiIO& io = ImGui::GetIO();
    if (io.Fonts->Fonts.empty()) io.Fonts->AddFontDefault();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    static const ImWchar kRanges[] = {0x0020, 0x007E, 0};
    cfg.GlyphRanges = kRanges;
    g_font = io.Fonts->AddFontFromMemoryTTF(const_cast<uint8_t*>(menu_fonts::BarlowCondensed_SemiBoldItalic),
                                            int(menu_fonts::BarlowCondensed_SemiBoldItalic_size), kBakePx, &cfg);
    menu::PauseSetup(launcher::Look());  // the in-game panel (F1, or both stick clicks held)
}

namespace {
void DrawFps(double fps) {
    if (!g_show_fps || fps <= 0) return;
    const app::Picture p = app::LastPicture();
    if (p.w <= 0 || p.h <= 0) return;
    // the picture is in window pixels; ImGui works in points
    const ImGuiIO& io = ImGui::GetIO();
    const float fx = io.DisplayFramebufferScale.x > 0 ? io.DisplayFramebufferScale.x : 1.0f;
    const float fy = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1.0f;
    const float px = p.x / fx, py = p.y / fy, pw = p.w / fx, ph = p.h / fy;
    ImFont* font = g_font ? g_font : ImGui::GetFont();
    const float size = std::fmax(14.0f, ph * 0.028f);
    char text[16];
    std::snprintf(text, sizeof text, "%d FPS", int(std::lround(fps)));
    const ImVec2 t = font->CalcTextSizeA(size, 1e9f, 0, text);
    const float padX = size * 0.45f, padY = size * 0.18f, margin = size * 0.6f;
    const ImVec2 b{px + pw - margin, py + margin + t.y + 2 * padY};
    const ImVec2 a{b.x - t.x - 2 * padX, py + margin};
    ImDrawList* d = ImGui::GetForegroundDrawList();
    d->AddRectFilled(a, b, IM_COL32(0, 0, 0, 120), size * 0.3f);
    d->AddText(font, size, {a.x + padX, a.y + padY}, IM_COL32(255, 255, 255, 225), text);
}
}  // namespace

// GameInfo::ui: everything the game draws over the picture
void DrawOverlay(double fps) {
    if (menu::PausePanel(launcher::Look())) return;  // paused: the panel alone
    DrawExitHint(fps);
    DrawFps(fps);
}
