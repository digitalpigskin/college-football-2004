// The quit combo's icons on the main menu. hooks.cpp has the title draw an "Exit" label in its own font on a
// second row under "Select"; this draws the four buttons after it on the host's overlay: L and R as key caps,
// Back and Start as the round View and Menu buttons of a current pad. The shapes are drawn here, no images.
#include <algorithm>
#include <cmath>

#include "imgui.h"

#include "app/app.h"
#include "common/main_menu.h"

namespace {

// the row in guest frame coordinates (640 x 480), centred under the Profile and Select entries: the label ends near
// x 370, the icons follow it
constexpr float kRowY = 438.5f;     // centre line of the row
constexpr float kFirstX = 376.0f;   // left edge of the L icon
constexpr float kPitch = 23.5f;     // icon to icon
constexpr float kSize = 19.0f;      // icon height

struct Mapper {
    app::Picture p;
    float sx = 1, sy = 1, ox = 0, oy = 0;  // guest to ImGui coordinates
    ImVec2 operator()(float gx, float gy) const { return {ox + gx * sx, oy + gy * sy}; }
};

ImU32 Grey(int v, int a = 255) { return IM_COL32(v, v, v, a); }

void KeyCap(ImDrawList* d, ImVec2 c, float s, char letter) {
    const float w = s * 0.78f, h = s;
    const ImVec2 a{c.x - w / 2, c.y - h / 2}, b{c.x + w / 2, c.y + h / 2};
    d->AddRectFilledMultiColor(a, b, Grey(92), Grey(92), Grey(38), Grey(38));
    d->AddRect(a, b, Grey(190), s * 0.18f, 0, std::max(1.0f, s * 0.07f));
    const float t = std::max(1.2f, s * 0.12f);
    const float x0 = c.x - w * 0.20f, top = c.y - h * 0.27f, bot = c.y + h * 0.27f;
    if (letter == 'L') {
        const ImVec2 pts[] = {{x0, top}, {x0, bot}, {c.x + w * 0.24f, bot}};
        d->AddPolyline(pts, 3, IM_COL32_WHITE, 0, t);
    } else {
        // each part its own stroke: a single path's thick joins overshoot into a blob at larger sizes
        const float mid = c.y - h * 0.01f, r = (mid - top) / 2, bx = c.x + w * 0.04f;
        d->AddLine({x0, top}, {x0, bot}, IM_COL32_WHITE, t);
        d->AddLine({x0, top}, {bx, top}, IM_COL32_WHITE, t);
        d->AddLine({x0, mid}, {bx, mid}, IM_COL32_WHITE, t);
        d->PathArcTo({bx, top + r}, r, -1.5708f, 1.5708f, 12);
        d->PathStroke(IM_COL32_WHITE, 0, t);
        d->AddLine({c.x - w * 0.02f, mid}, {c.x + w * 0.24f, bot}, IM_COL32_WHITE, t);
    }
}

void RoundButton(ImDrawList* d, ImVec2 c, float s, bool menu) {
    const float r = s * 0.5f;
    d->AddCircleFilled(c, r, Grey(34), 32);
    d->AddCircleFilled({c.x, c.y - r * 0.08f}, r * 0.86f, Grey(58), 32);
    d->AddCircle(c, r, Grey(150), 32, std::max(1.0f, s * 0.06f));
    const float t = std::max(1.0f, s * (menu ? 0.085f : 0.065f));
    if (menu) {
        // three bars
        for (int i = -1; i <= 1; i++) {
            const float y = c.y + i * s * 0.16f;
            d->AddLine({c.x - s * 0.21f, y}, {c.x + s * 0.21f, y}, IM_COL32_WHITE, t);
        }
    } else {
        // two overlapping windows: the back one up and left, the front one filled over it
        const float w = s * 0.38f, h = s * 0.28f, k = s * 0.075f;
        d->AddRect({c.x - w / 2 - k, c.y - h / 2 - k}, {c.x + w / 2 - k, c.y + h / 2 - k}, IM_COL32_WHITE, s * 0.03f, 0, t);
        const ImVec2 a{c.x - w / 2 + k, c.y - h / 2 + k}, b{c.x + w / 2 + k, c.y + h / 2 + k};
        d->AddRectFilled(a, b, Grey(58), s * 0.03f);
        d->AddRect(a, b, IM_COL32_WHITE, s * 0.03f, 0, t);
    }
}

}  // namespace

void DrawExitHint(double) {
    // the label goes with the menu at once, so the icons only stay while it was drawn in the last frames
    if (!MainMenuShown(60)) return;
    Mapper m;
    m.p = app::LastPicture();
    if (m.p.w <= 0 || m.p.gx1 <= m.p.gx0 || m.p.gy1 <= m.p.gy0) return;
    // the picture is in window pixels; ImGui works in points
    const ImGuiIO& io = ImGui::GetIO();
    const float fx = io.DisplayFramebufferScale.x > 0 ? io.DisplayFramebufferScale.x : 1.0f;
    const float fy = io.DisplayFramebufferScale.y > 0 ? io.DisplayFramebufferScale.y : 1.0f;
    m.sx = m.p.w / (m.p.gx1 - m.p.gx0) / fx;
    m.sy = m.p.h / (m.p.gy1 - m.p.gy0) / fy;
    m.ox = m.p.x / fx - m.p.gx0 * m.sx;
    m.oy = m.p.y / fy - m.p.gy0 * m.sy;
    ImDrawList* d = ImGui::GetForegroundDrawList();
    const float s = kSize * m.sy;
    for (int i = 0; i < 4; i++) {
        const ImVec2 c = m(kFirstX + kSize / 2 + i * kPitch, kRowY);
        if (i < 2) KeyCap(d, c, s, i == 0 ? 'L' : 'R');
        else RoundButton(d, c, s, i == 3);
    }
}
