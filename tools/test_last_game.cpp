// The last game's advice (sdk/runtime/app/last_game.h): when a step of settings is offered, and which.
#include <cstdio>

#include "app/last_game.h"

using app::Advice;
using app::LastGame;

namespace {
int failures = 0;

void Check(const char* what, const Advice& a, int dir, bool msaa = false, uint32_t to = 0) {
    const bool ok = a.dir == dir && (!dir || (a.msaa == msaa && a.to == to));
    if (!ok) failures++;
    std::printf("%s %s: dir %d %s %u -> %u\n", ok ? "ok  " : "FAIL", what, a.dir, a.msaa ? "msaa" : "scale", a.from, a.to);
}

LastGame Game(uint32_t percent, uint32_t msaa, uint32_t seconds, uint32_t dipped, float high, float dip) {
    LastGame g;
    g.seconds = seconds, g.dipped = dipped, g.gpu_ms = high, g.gpu_high_ms = high, g.gpu_dip_ms = dip;
    g.render_percent = percent, g.msaa = msaa, g.width = 1920, g.height = 1080, g.renderer = "vulkan";
    return g;
}
}  // namespace

int main() {
    LastGame g;
    Check("no game yet", app::Advise(g, g, 8), 0);

    g = Game(100, 8, 600, 60, 19, 19);
    Check("dips at 8x", app::Advise(g, g, 8), -1, true, 4);
    g = Game(100, 2, 600, 60, 19, 19);
    Check("dips at 2x", app::Advise(g, g, 8), -1, true, 0);
    g = Game(200, 8, 600, 60, 19, 19);
    Check("dips above 100%: the scale first", app::Advise(g, g, 8), -1, false, 150);
    g = Game(100, 0, 600, 60, 19, 19);
    Check("dips without anti-aliasing", app::Advise(g, g, 8), -1, false, 75);
    g = Game(50, 0, 600, 60, 19, 19);
    Check("nothing left to lower", app::Advise(g, g, 8), 0);

    g = Game(100, 8, 600, 30, 19, 19);
    Check("5% is not more than 5%", app::Advise(g, g, 8), 0);
    g = Game(100, 8, 600, 60, 6, 6);
    Check("dips with the card idle", app::Advise(g, g, 8), 0);
    g = Game(100, 8, 119, 60, 19, 19);
    Check("too little play", app::Advise(g, g, 8), 0);
    g = Game(100, 8, 600, 60, 19, 19), g.declined = -1;
    Check("declined", app::Advise(g, g, 8), 0);

    g = Game(100, 4, 600, 2, 5, 0);
    Check("room to spare", app::Advise(g, g, 8), 1, true, 8);
    Check("room, but little memory", app::Advise(g, g, 2), 0);
    g.slow_percent = 100, g.slow_msaa = 8;
    Check("8x was too slow before", app::Advise(g, g, 8), 0);
    g = Game(75, 0, 600, 0, 5, 0);
    Check("room below 100%", app::Advise(g, g, 8), 1, false, 100);
    g = Game(100, 8, 600, 0, 5, 0);
    Check("nothing left to raise", app::Advise(g, g, 8), 0);
    g = Game(100, 0, 600, 0, 0, 0);
    Check("steady, GPU time unknown", app::Advise(g, g, 8), 0);
    g = Game(100, 0, 299, 0, 5, 0);
    Check("steady, short game", app::Advise(g, g, 8), 0);

    g = Game(100, 8, 600, 60, 19, 19);
    LastGame now = g;
    now.msaa = 4;
    Check("settings changed since", app::Advise(g, now, 8), 0);
    now = g, now.height = 720;
    Check("another display size", app::Advise(g, now, 8), 0);

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
