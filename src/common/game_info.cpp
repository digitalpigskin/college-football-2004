// What the runtime asks of this game. Strings must be set; hooks may stay null.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>

#include "app/app.h"
#include "launcher/launcher.h"
#include "common/input_kbm.h"
#include "common/main_menu.h"
#include "core/input.h"
#include "core/log.h"


// The field's base (3526-index) and grass (190-index) meshes lie on the same z = 0 plane and both
// draw with depth func LESS; the grass must win. Host GPUs (and the xbased reference) round each
// vertex's depth differently and leave grey bands (issue #11), so this title lets depth ties
// pass. XBE_VK_ZLESS_AS_LEQUAL=0 restores the console's literal LESS.
// Ties are not enough on every GPU: the base can still win by under one depth step, and the grey
// grass-detail layer it carries shows through the turf in wedges (issue #41, on Windows and
// Linux). So the 3526-index base is pushed back, and the 190-index grass under the
// alpha-blended overlay quads drawn over it too (issue #81): with only the base at 2 steps, the
// overlay lost to the grass in about 3% of field frames, a one-frame brightening of the near turf.
// The base must stay furthest back or the grass loses to it and the turf turns grey; 200 and 100
// steps cut the flashes about 15 times on both platforms (#81). XBE_VK_ZBIAS_INDEXED=off turns
// both off.
static int SetDefault(const char* name, const char* value) {
#if defined(_WIN32)
    // no setenv in the MSVC runtime; same effect, overwrite = 0
    return std::getenv(name) ? 0 : _putenv_s(name, value);
#else
    return setenv(name, value, 0);
#endif
}
[[maybe_unused]] static const int kZlessDefault = SetDefault("XBE_VK_ZLESS_AS_LEQUAL", "1");
// Reversed depth (the SDK default since #93) fixes the flashes without a bias: 3 one-frame flashes in
// 9537 frames and no grey seam. The bias stays the default only with XBE_VK_REVERSED_Z=0.
static bool NormalDepth() { const char* v = std::getenv("XBE_VK_REVERSED_Z"); return v && *v == '0'; }
[[maybe_unused]] static const int kBaseBiasDefault = NormalDepth() ? SetDefault("XBE_VK_ZBIAS_INDEXED", "3526:200,190:100") : 0;

namespace {

// Opt-in self-test (NCAA_AUTOSTART): a scripted pad on port 0, a repeating 8 s cycle from
// ~2 s after the first poll: Start held 0-0.5 s, then A (analog[0] = 0xFF, the Xbox
// pressure byte) at 3.0-3.5 s and 5.0-5.5 s. A title that sits on an attract/loading screen
// waits for either; the cycle keeps offering both. Only ORs bits/bytes in.

// Step mode (NCAA_STEP=<path>): each new token in the file is a timed pulse train on port 0,
// so a headless driver can do press -> capture -> decide -> press. Tokens: START, A, B, X, Y,
// BACK, UP, DOWN, LEFT, RIGHT, LSUP, LSDOWN, LSLEFT, LSRIGHT, BLACK, WHITE, LT, RT, LTHUMB,
// RTHUMB; NAMExN sends N pulses and A+B holds several together (NCAA_STEP_PULSE_MS long, default 600). Anything else releases the buttons. The
// scripted controller stays connected on port 0 between pulses.

bool StepPad(int port, input::Pad& pad) {
    static const char* path = std::getenv("NCAA_STEP");
    if (!path || !path[0] || port != 0) return false;
    pad.connected = true;
    using namespace std::chrono;
    static std::mutex lock;
    std::lock_guard<std::mutex> guard(lock);
    static std::string held;
    static int64_t last_read = 0, held_since = 0;
    static long applied_seq = -1;
    static unsigned long poll_no = 0;
    const double timeScale = [] {
        const char* v = std::getenv("XBE_TIME_SCALE");
        double d = v ? std::atof(v) : 1.0;
        return d > 0.0 ? d : 1.0;
    }();
    const int64_t now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    if (now - last_read >= int64_t(50 / timeScale)) {
        last_read = now;
        std::string token;
        if (FILE* f = std::fopen(path, "r")) {
            char buf[48] = {};
            if (std::fgets(buf, sizeof buf, f)) token = buf;
            std::fclose(f);
        }
        while (!token.empty() && (token.back() == '\n' || token.back() == '\r' || token.back() == ' ')) token.pop_back();
        // Optional "seq token" form: ack the applied sequence at the guest poll.
        long seq = -1;
        const size_t sp = token.find(' ');
        if (sp != std::string::npos && sp > 0 && token.find_first_not_of("0123456789") == sp) {
            seq = std::atol(token.c_str());
            token = token.substr(sp + 1);
        }
        if (token != held || (seq >= 0 && seq != applied_seq)) {
            held = token;
            held_since = now;
            if (seq >= 0) applied_seq = seq;
            if (std::getenv("XBE_TRACE_PADSTALE")) {
                LOGI("PADACK seq=%ld token=%s poll=%lu now_ms=%lld",
                     seq, held.c_str(), poll_no, (long long)now);
            }
        }
    }
    if (held.empty() || held == "NONE") return true;
    std::string name = held;
    int count = 1;
    if (const size_t x = held.rfind('x'); x != std::string::npos && x + 1 < held.size() &&
        held.find_first_not_of("0123456789", x + 1) == std::string::npos) {
        count = std::atoi(held.c_str() + x + 1);
        name = held.substr(0, x);
        if (count < 1) count = 1;
        if (count > 40) count = 40;
    }
    poll_no++;
    // NAME:N presses an analog button (A B X Y BLACK WHITE LT RT) at pressure N (0-255) instead of 255
    uint8_t level = 0xFF;
    if (const size_t c = name.find(':'); c != std::string::npos) {
        level = uint8_t(std::clamp(std::atoi(name.c_str() + c + 1), 0, 255));
        name = name.substr(0, c);
    }
    const bool stick = name.starts_with("LS") || name.starts_with("RS");
    // NCAA_STEP_PULSE_MS: button press length (default 600 ms). Menus auto-repeat a held
    // direction, so 150 ms (xbased's XTest key hold) is one step per token.
    static const int64_t pulse = [] {
        const char* v = std::getenv("NCAA_STEP_PULSE_MS");
        const long ms = v ? std::atol(v) : 0;
        return int64_t(ms > 0 ? ms : 600);
    }();
    const int64_t half = int64_t((stick ? 500 : pulse) / timeScale);
    const int64_t phase = (now - held_since) / half;
    if (phase >= 2 * count || (phase & 1)) return true;
    // NAME+NAME holds several at once (LT+RT+BACK+START)
    for (size_t from = 0; from <= name.size();) {
        size_t to = name.find('+', from);
        if (to == std::string::npos) to = name.size();
        const std::string part = name.substr(from, to - from);
        from = to + 1;
        if (part == "START") pad.buttons = uint16_t(pad.buttons | 0x0010);
        else if (part == "BACK") pad.buttons = uint16_t(pad.buttons | 0x0020);
        else if (part == "UP") pad.buttons = uint16_t(pad.buttons | 0x0001);
        else if (part == "DOWN") pad.buttons = uint16_t(pad.buttons | 0x0002);
        else if (part == "LEFT") pad.buttons = uint16_t(pad.buttons | 0x0004);
        else if (part == "RIGHT") pad.buttons = uint16_t(pad.buttons | 0x0008);
        else if (part == "A") { pad.analog[0] = level; pad.buttons = uint16_t(pad.buttons | 0x1000); }
        else if (part == "B") { pad.analog[1] = level; pad.buttons = uint16_t(pad.buttons | 0x2000); }
        else if (part == "X") { pad.analog[2] = level; pad.buttons = uint16_t(pad.buttons | 0x4000); }
        else if (part == "Y") { pad.analog[3] = level; pad.buttons = uint16_t(pad.buttons | 0x8000); }
        else if (part == "LSUP") pad.ly = 30000;
        else if (part == "LSDOWN") pad.ly = -30000;
        else if (part == "LSLEFT") pad.lx = -30000;
        else if (part == "LSRIGHT") pad.lx = 30000;
        else if (part == "RSUP") pad.ry = 30000;
        else if (part == "RSDOWN") pad.ry = -30000;
        else if (part == "RSLEFT") pad.rx = -30000;
        else if (part == "RSRIGHT") pad.rx = 30000;
        // Black/White are analog pressure buttons on the original pad; the game's
        // Coach Cam reads the White pressure byte, so do not set the digital bits.
        else if (part == "BLACK") pad.analog[4] = level;
        else if (part == "WHITE") pad.analog[5] = level;
        else if (part == "LT") pad.analog[6] = level;
        else if (part == "RT") pad.analog[7] = level;
        else if (part == "LTHUMB") pad.buttons = uint16_t(pad.buttons | 0x0040);
        else if (part == "RTHUMB") pad.buttons = uint16_t(pad.buttons | 0x0080);
    }
    return true;
}

static void PadSources(int port, input::Pad& pad) {
    if (StepPad(port, pad)) return;
    // the keyboard and mouse as port 0's pad (input_kbm.cpp), merged with a real controller there
    kbm::Apply(port, pad);
    static const bool enabled = [] {
        const char* v = std::getenv("NCAA_AUTOSTART");
        return v && v[0] && std::strcmp(v, "0") != 0;
    }();
    if (!enabled || port != 0) return;
    using namespace std::chrono;
    static std::atomic<int64_t> first_ms{0};
    static std::atomic<bool> start_down{false}, a_down{false};
    const int64_t now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    int64_t expected = 0;
    if (first_ms.compare_exchange_strong(expected, now)) {
        LOGI("ncaa2004 autostart: enabled, scripted Start/A cycle from ~2 s");
        return;
    }
    const int64_t elapsed = now - first_ms.load(std::memory_order_relaxed);
    const int64_t phase = elapsed >= 2000 ? (elapsed - 2000) % 8000 : -1;
    const bool start = phase >= 0 && phase < 500;
    const bool a = (phase >= 3000 && phase < 3500) || (phase >= 5000 && phase < 5500);
    if (start) {
        pad.connected = true;
        pad.buttons = uint16_t(pad.buttons | 0x0010);
        if (!start_down.exchange(true)) LOGI("ncaa2004 autostart: synthetic Start");
    } else if (start_down.exchange(false)) {
        LOGI("ncaa2004 autostart: Start released");
    }
    if (a) {
        pad.connected = true;
        if (pad.analog[0] < 0xFF) pad.analog[0] = 0xFF;
        if (!a_down.exchange(true)) LOGI("ncaa2004 autostart: synthetic A");
    } else if (a_down.exchange(false)) {
        LOGI("ncaa2004 autostart: A released");
    }
}

// Quit combo: hold L + R + Back + Start on any controller for half a second on the main menu to leave, the same
// as closing the window (the title itself has no exit). While L, R and Back are held there, Start and Back are
// kept from the game, or Start would pick Play Now and take the menu away mid-hold.
static void QuitCombo(int port, input::Pad& pad) {
    static std::atomic<int64_t> since[4]{};
    static std::atomic<bool> fired{false};
    if (port < 0 || port > 3) return;
    const bool chord = (pad.buttons & 0x0020) && pad.analog[6] >= 0x80 && pad.analog[7] >= 0x80;
    if (!chord || !MainMenuShown()) {
        since[port] = 0;
        return;
    }
    const bool start = pad.buttons & 0x0010;
    pad.buttons = uint16_t(pad.buttons & ~0x0030);
    if (!start) {
        since[port] = 0;
        return;
    }
    const int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now().time_since_epoch())
                            .count();
    const int64_t t = since[port].load();
    if (!t) {
        since[port] = now;
    } else if (now - t >= 500 && !fired.exchange(true)) {
        LOGI("quit: L + R + Back + Start held on the main menu, port %d", port);
        app::RequestQuit();
    }
}

void AutostartPad(int port, input::Pad& pad) {
    PadSources(port, pad);
    QuitCombo(port, pad);
}

}  // namespace

// settings.toml skip_message_hold: close storage messages ("Loading settings from hard disk.")
// when their work is done instead of after the game's 2.7 s minimum display time (hooks.cpp,
// 0x172400). Host smoothing, on by default; false restores the original timing.
bool g_skip_message_hold = true;
// settings.toml hide_progress_popups: do not draw the storage progress popups ("Checking hard
// disk.", "Loading ...", "Saving ...") or the dimmed backdrop behind them (hooks.cpp, 0x2553E0).
// Popups with buttons always show. Host smoothing, on by default; false shows them as the game does.
bool g_hide_progress_popups = true;
// settings.toml fast_boot_storage: run the game clock 8x while the hidden storage popups after START are up, until
// the main menu first appears (hooks.cpp, FastBootClock). Host smoothing, on by default; false keeps normal time.
bool g_fast_boot_storage = true;
// settings.toml show_fps: a small frame rate readout in the top right corner of the picture (fps_overlay.cpp).
// Off by default.
bool g_show_fps = false;

const app::GameInfo app::kGame = {
    .title = L"NCAA Football 2004",
    .short_title = L"NCAA Football 2004",
    .name = L"NCAA2004",
    .log = "ncaa2004",
    .settings = "settings.toml",
    .splash = L"splash",
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its Data folder beside it.",
    .images = {{"default.xbe", "NCAA2004"}},
    .options = {{"skip_message_hold", &g_skip_message_hold, nullptr},
                {"hide_progress_popups", &g_hide_progress_popups, nullptr},
                {"fast_boot_storage", &g_fast_boot_storage, nullptr},
                {"show_fps", &g_show_fps, nullptr}},
    .load = nullptr,
    .save = nullptr,
    .init = nullptr,
#if !defined(_WIN32) || defined(XBE_HOST_SDL)
    .launcher = launcher::Frame,
    .launcher_wanted = launcher::Wanted,
#endif
    .loaded = nullptr,
    .window = &SetupOverlay,
#if defined(_WIN32) && !defined(XBE_HOST_SDL)
    .message = &kbm::Message,  // the Win32 host's keys reach the keyboard pad as window messages
#else
    .message = nullptr,  // the SDL host: input_kbm.cpp reads SDL's keyboard state itself
#endif
    .ui = &DrawOverlay,
    .pad = &AutostartPad,
    .rumble = nullptr,
    .picture_top = 0,
    .picture_height = 0,
    .mouse = kbm::NoteMouse,
};
