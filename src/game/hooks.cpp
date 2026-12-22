// Game-specific overrides. A strong definition replaces the recompiled function at that
// address; the original stays reachable as __imp__sub_XXXXXXXX.
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <atomic>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <chrono>

static bool g_teamSelectSeen = false;
static bool g_playCallSeen = false;
#include "core/log.h"
#include "kernel/kernel.h"
#include "kernel/memory.h"
#include "common/main_menu.h"
#include "cpu/x86_ops.h"
#include "gpu/shot.h"
#include "xdk/d3d8.h"
#include "xdk/d3d8_rec.h"

extern bool g_skip_message_hold;     // settings.toml skip_message_hold (src/common/game_info.cpp)
extern bool g_hide_progress_popups;  // settings.toml hide_progress_popups (src/common/game_info.cpp)
extern bool g_fast_boot_storage;     // settings.toml fast_boot_storage (src/common/game_info.cpp)

// Current FLDOBJ part being rendered (0x1FB270's eax/ecx), so the mesh-list and
// mesh-entry traces can be limited to the field part 3.
static uint32_t g_fldPart = 0xFFFFFFFFu;
static uint32_t g_fldObj = 0u;

// Guest RAM window (64 MiB at 0x80000000). Trace code only dereferences guest
// addresses inside it, so a corrupt list/entry pointer cannot fault the host.
static inline bool GuestRam(uint32_t a) { return a >= 0x80000000u && a < 0x84000000u; }

namespace {

// The title's file-integrity validator. sub_001F4DD0 enables it at boot through
// sub_0024C0E0(1, 3, 0); the validator then opens a companion "CST*.DAT" checksum file for
// every data file (sub_0024FBD0). That file is not on the disc, the open fails, the object's
// +0x88 index stays NULL, and sub_0024FB10 copies the directory into it and faults.
//
// The validator is a debug/anti-tamper path; with the flag clear (0x42EED0 == 0) the library
// takes its normal file path and never touches +0x88. Clear it after every enable, so the
// title's own call still runs its two setup routines but validation stays off.
constexpr uint32_t kFileValidation = 0x42EED0;

// Diagnostic counters for the GameLoop state-machine trace. Host-side only.
uint32_t g_state_4d090_calls = 0;
uint32_t g_state_4d190_calls = 0;
uint32_t g_state_trace_budget = 4000;

}  // namespace

X86_FUNC(__imp__sub_0024C0E0);

X86_FUNC(sub_0024C0E0) {
    __imp__sub_0024C0E0(ctx, base);
    X86_MEM8(kFileValidation) = 0;
}

// This XDK 5455 wrapper programs the voice LFO. It was formerly bound to the
// SDK's no-op SetFilter HLE, so retain that behavior on host-created buffers.
// The real SetFilter is 0x30EAC5 and must not be interpreted as SetFormat.
X86_FUNC(sub_0030EA8D) {
    (void)base;
    ctx.eax = 0;
    ctx.esp += 12; // ret 8: pop the return address and two arguments
}

// Guest state flush 0x18F40 reads CDevice->VertexShader at +0x37C and walks its flags. The host's
// D3DDevice_SetVertexShader HLE keeps the shader in g_state and never writes that guest field, so
// the menu path hits it NULL (fault at guest 0x4). The helper only emits vertex-shader constants
// the host already has; returning without the guest body is safe.
X86_FUNC(__imp__sub_00018F40);

X86_FUNC(sub_00018F40) {
    (void)base;
    // The original entry does push esi; ... pop esi; ret (net +4). Skipping the
    // body must still emulate that guest exit stack effect; otherwise every
    // screen-11 descriptor frame leaks 4 bytes.
    ctx.esp += 4;
}

// The next frame of that flush (sub_0001FFE0) walks guest-only D3D state tables (0x31930..) that
// the host HLE does not populate. Its pushes are guest GPU state the Vulkan renderer reconstructs
// from g_state, so skipping the guest body avoids a stale-pointer fault without changing rendering.
X86_FUNC(__imp__sub_0001FFE0);

X86_FUNC(sub_0001FFE0) {
    (void)base;
    // Original: sub esp,8; ... pop esi; add esp,8; ret 4 (net +8).
    ctx.esp += 8;
}

// The guest state-flush dispatcher 0x20EC0 walks CDevice fields (notably +0x37C, the current
// vertex shader) that the host HLE keeps in g_state instead of guest memory. Its children
// (0x1FFE0, 0x201C0, 0x20970, 0x20CC0) only emit GPU state the Vulkan renderer already has, so
// the whole dispatcher is skipped. HLE'd draws and swaps never enter it.
X86_FUNC(__imp__sub_00020EC0);

X86_FUNC(sub_00020EC0) {
    (void)base;
    // Original: push ebx; push esi; ... pop esi; pop ebx; ret (net +4).
    ctx.esp += 4;
}

// Query flush/result function 0x118E0: writes the 6-dword command block at
// [0x31A58]+0x199C and returns the globals 0x3098C/0x30990/0x30994. Log-only;
// XBE_TRACE_VISFLUSH=1 dumps the block to decode the visibility report method.
X86_FUNC(__imp__sub_000118E0);
X86_FUNC(sub_000118E0) {
    static const bool trace = std::getenv("XBE_TRACE_VISFLUSH") != nullptr;
    if (trace) {
        static uint32_t n = 0;
        if (++n <= 40 || n % 500 == 0) {
            const uint32_t c = X86_MEM32(0x31A58u);
            LOGE("VISFLUSH n=%u ctx=%08X blk=%08X %08X %08X %08X %08X %08X res=%08X/%08X/%08X",
                 n, c,
                 c ? X86_MEM32(c + 0x199Cu) : 0, c ? X86_MEM32(c + 0x19A0u) : 0,
                 c ? X86_MEM32(c + 0x19A4u) : 0, c ? X86_MEM32(c + 0x19A8u) : 0,
                 c ? X86_MEM32(c + 0x19ACu) : 0, c ? X86_MEM32(c + 0x19B0u) : 0,
                 X86_MEM32(0x3098Cu), X86_MEM32(0x30990u), X86_MEM32(0x30994u));
        }
    }
    __imp__sub_000118E0(ctx, base);
}

// Observe the title's visibility-test result consumer without supplying a result.
// Its XDK 5455 implementation returns 0x88760828 while the GPU report is pending.
X86_FUNC(__imp__sub_00011580);
X86_FUNC(sub_00011580) {
    static const bool trace = std::getenv("XBE_TRACE_VISIBILITY") != nullptr;
    if (!trace) {
        __imp__sub_00011580(ctx, base);
        return;
    }
    const uint32_t caller = X86_MEM32(ctx.esp);
    const uint32_t id = X86_MEM32(ctx.esp + 4);
    const uint32_t out = X86_MEM32(ctx.esp + 8);
    __imp__sub_00011580(ctx, base);
    static std::atomic<uint64_t> calls{0}, pending{0}, complete{0}, other{0};
    const uint64_t n = ++calls;
    if (ctx.eax == 0x88760828u) ++pending;
    else if (ctx.eax == 0) ++complete;
    else ++other;
    if (n <= 8 || n % 500 == 0) {
        // Map the test id to the D3D context result table: ctx+0x3BC holds the
        // table pointers; the record is table[id>>8] + (id&0xFF)*0x10 with the
        // result dword at +0x0C. The GPU report offsets are 0x100000+slot*0x10.
        const uint32_t d3d = X86_MEM32(0x31A58u);
        const uint32_t tbl = d3d ? X86_MEM32(d3d + 0x3BCu + ((id >> 8) & 3u) * 4u) : 0;
        const uint32_t rec = tbl + ((id & 0xFFu) << 4);
        LOGI("visibility result calls=%llu pending=%llu complete=%llu other=%llu caller=%08X id=%08X status=%08X value=%08X tbl=%08X rec=%08X rec0C=%08X",
             (unsigned long long)n, (unsigned long long)pending.load(), (unsigned long long)complete.load(),
             (unsigned long long)other.load(), caller, id, ctx.eax, ctx.eax == 0 && out ? X86_MEM32(out) : 0,
             tbl, rec, rec ? X86_MEM32(rec + 0x0Cu) : 0);
    }
}



// Team/controller commit arming: 0x13B6D0 ORs 0x4 into engine+0x18F4.
// XBE_TRACE_TEAMCOMMIT=1 is read-only.
static bool StartGameTrace() { static const bool on = std::getenv("XBE_TRACE_STARTGAME") != nullptr; return on; }

static bool Phase1Trace();
static uint64_t Phase1Ms();
static void LogGateWrite(const char* tag, uint32_t before, uint32_t after, uint32_t caller, uint8_t* base);
static void Phase1Note(uint32_t addr);
static uint32_t ModeRead32(uint8_t* base, uint32_t addr);

X86_FUNC(__imp__sub_0013B6D0);
X86_FUNC(sub_0013B6D0) {
    if (Phase1Trace()) {
        const uint32_t c90 = X86_MEM32(0x480C90u), eng = X86_MEM32(0x48077Cu);
        LOGE("P1 CALL13B6D0 t=%llu caller=%08X c90=%08X c90state=%08X engflags=%08X",
             (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), c90,
             ModeRead32(base, c90 + 0x2Cu), ModeRead32(base, eng + 0x18F4u));
        Phase1Note(0x0013B6D0u);
    }
    if (std::getenv("XBE_TRACE_TEAMCOMMIT")) {
        uint32_t eng = X86_MEM32(0x48077Cu);
        LOGE("TEAMCOMMIT caller=%08X eng=%08X state=%08X flags=%08X d0=%08X d1=%08X",
             X86_MEM32(ctx.esp), eng, eng ? X86_MEM32(eng + 0x18F0) : 0xFFFFFFFFu,
             eng ? X86_MEM32(eng + 0x18F4) : 0xFFFFFFFFu,
             X86_MEM32(0x4808F0u), X86_MEM32(0x480C90u));
    }
    __imp__sub_0013B6D0(ctx, base);
    if (StartGameTrace()) {
        uint32_t e1 = X86_MEM32(0x48077Cu);
        LOGE("STARTGAME 13B6D0 leave state=%u flags=%08X gate=%02X mode=%08X",
             e1 ? X86_MEM32(e1 + 0x18F0u) : 0u, e1 ? X86_MEM32(e1 + 0x18F4u) : 0u,
             X86_MEM8(0x481614u), X86_MEM32(0x480860u));
    }
}

// Trace the container helper 0x23A540 and its table calls while debugging the UI callback
// relocation. Set XBE_TRACE_MAP=1. This logs the entry stack and the two indirect calls so a
// calling-convention/stack imbalance is visible instead of guessed. Not on the normal path.
X86_FUNC(__imp__sub_0023A540);

X86_FUNC(sub_0023A540) {
    static const bool trace = std::getenv("XBE_TRACE_MAP") != nullptr;
    if (trace)
        LOGE("map 23A540 ENTER ret=%08X esp=%08X arg0=%08X arg1=%08X arg2=%08X arg3=%08X arg4=%08X arg5=%08X",
             X86_MEM32(ctx.esp), ctx.esp, X86_MEM32(ctx.esp + 4), X86_MEM32(ctx.esp + 8),
             X86_MEM32(ctx.esp + 0xC), X86_MEM32(ctx.esp + 0x10), X86_MEM32(ctx.esp + 0x14),
             X86_MEM32(ctx.esp + 0x18));
    __imp__sub_0023A540(ctx, base);
}






// Font glyph quad emitter 0x22A810. Logs the font object's UV scale and the
// glyph record's screen/UV fields. Set XBE_TRACE_FONT_UV=1; diagnostic only.
X86_FUNC(__imp__sub_0022A810);
X86_FUNC(sub_0022A810) {
    static const bool trace = std::getenv("XBE_TRACE_FONT_UV") != nullptr;
    static int count = 0;
    if (trace && count < 24) {
        count++;
        uint32_t font = X86_MEM32(ctx.esp + 4), glyph = X86_MEM32(ctx.esp + 8);
        float su, sv; uint32_t ub = X86_MEM32(font + 0x1c), vb = X86_MEM32(font + 0x20);
        std::memcpy(&su, &ub, 4); std::memcpy(&sv, &vb, 4);
        LOGE("FONTUV font=%08X scale=(%.8f,%.8f) glyph=%08X xywh=%08X %08X %08X %08X uv=%08X %08X",
             font, double(su), double(sv), glyph, X86_MEM32(glyph), X86_MEM32(glyph + 4),
             X86_MEM32(glyph + 8), X86_MEM32(glyph + 12), X86_MEM32(glyph + 16), X86_MEM32(glyph + 18));
    }
    __imp__sub_0022A810(ctx, base);
}

// Team-select handshake trace state (run-scoped by the harness-supplied id).
static const char* g_runId = std::getenv("XBE_RUN_ID") ? std::getenv("XBE_RUN_ID") : "";
static volatile unsigned g_navSeq = 0;
static volatile unsigned g_obsSeq = 0;
static volatile unsigned g_navTeams0 = 0, g_navTeams1 = 0;

// UI text object renderer 0x2E40E0. Logs the small text record's string and
// screen-space origin; set XBE_TRACE_UI_TEXT=1. This is a diagnostic only.
// The main menu is up while its first item, "Play Now", is drawn: the quit combo (game_info.cpp) works there only.
static std::atomic<int64_t> g_main_menu_ms{0};
static int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
bool MainMenuShown(int within_ms) { return NowMs() - g_main_menu_ms.load() < within_ms; }
static void NoteMainMenu(uint8_t* base, uint32_t rec) {
    const uint32_t obj = rec ? X86_MEM32(rec + 0x20) : 0;
    const uint32_t str = obj ? X86_MEM32(obj + 8) : 0;
    if (!str) return;
    static const char kItem[] = "Play Now";
    for (unsigned i = 0; i < sizeof kItem; i++)
        if (char(X86_MEM8(str + i)) != kItem[i]) return;
    g_main_menu_ms = NowMs();
}
X86_FUNC(__imp__sub_002E40E0);
// The quit combo's legend entry (game_info.cpp): one more label under the main menu's "Select". A copy of Select's
// text record with its own string goes to the renderer right after Select, so it lands in Select's frame of reference
// (right-aligned to the A icon) in the title's own font. Text records keep the string length at +0x25.
static void DrawExitLabel(X86Context& ctx, uint8_t* base, uint32_t select) {
    static uint32_t mem = 0;
    if (!mem) mem = mem::AllocSystem(0x80);
    if (!mem) return;
    const uint32_t rec = mem, obj = mem + 0x40, str = mem + 0x50;
    for (uint32_t i = 0; i < 0x40; i += 4) X86_MEM32(rec + i) = X86_MEM32(select + i);
    const uint32_t src = X86_MEM32(select + 0x20);
    for (uint32_t i = 0; i < 0xC; i += 4) X86_MEM32(obj + i) = X86_MEM32(src + i);
    static const char kText[] = "Exit";
    for (uint32_t i = 0; i < sizeof kText; i++) X86_MEM8(str + i) = uint8_t(kText[i]);
    X86_MEM32(obj + 8) = str;
    X86_MEM32(rec + 0x20) = obj;
    X86_MEM8(rec + 0x25) = uint8_t(sizeof kText - 1);
    // a row lower and left, so that with exit_hint.cpp's four icons after it the entry is centred under Profile and Select
    const int dx = -178, dy = 22;
    X86_MEM16(rec + 6) = uint16_t(int16_t(X86_MEM16(select + 6)) + dx);
    X86_MEM16(rec + 8) = uint16_t(int16_t(X86_MEM16(select + 8)) + dy);
    const uint32_t eax = ctx.eax, ecx = ctx.ecx, edx = ctx.edx, esp = ctx.esp;
    ctx.esp -= 4; X86_MEM32(ctx.esp) = rec;
    ctx.esp -= 4; X86_MEM32(ctx.esp) = 0;
    __imp__sub_002E40E0(ctx, base);
    ctx.eax = eax; ctx.ecx = ecx; ctx.edx = edx; ctx.esp = esp;
}
static bool IsSelectLabel(uint8_t* base, uint32_t rec) {
    const uint32_t obj = rec ? X86_MEM32(rec + 0x20) : 0;
    const uint32_t str = obj ? X86_MEM32(obj + 8) : 0;
    return str && X86_MEM32(str) == 0x656C6553u && X86_MEM16(str + 4) == 0x7463 && X86_MEM8(str + 6) == 0;  // "Select"
}
X86_FUNC(sub_002E40E0) {
    static const bool trace = std::getenv("XBE_TRACE_UI_TEXT") != nullptr;
    uint32_t p = ctx.ecx;  // ECX is the text record pointer at entry (fastcall-style caller)
    NoteMainMenu(base, X86_MEM32(ctx.esp + 4));
    if (trace) {
        uint32_t rec = X86_MEM32(ctx.esp + 4);
        if (rec) {
            uint32_t textObj = X86_MEM32(rec + 0x20);
            uint32_t str = textObj ? X86_MEM32(textObj + 8) : 0;
            char buf[48] = {};
            for (unsigned i = 0; i < 47 && str; i++) {
                char c = char(X86_MEM8(str + i));
                if (!c) break;
                buf[i] = (c >= 32 && c < 127) ? c : '.';
            }
            LOGE("UITEXT rec=%08X x=%d y=%d start=%u end=%u obj=%08X str=%08X color=%08X/%08X rgba=%08X %08X '%s'",
                 rec, int16_t(X86_MEM32(rec + 6) & 0xFFFF), int16_t(X86_MEM32(rec + 8) & 0xFFFF),
                 X86_MEM8(rec + 0x10), X86_MEM8(rec + 0xF), textObj, str,
                 X86_MEM32(rec + 0x18), X86_MEM32(rec + 0x1C), X86_MEM32(rec + 0xC), X86_MEM32(rec + 0xE), buf);
        }
    }
    static const bool mt = std::getenv("XBE_TRACE_MENUTICK") != nullptr;
    static unsigned mtN = 0;
    static unsigned lastNav = ~0u, lastT0 = ~0u, lastT1 = ~0u;
    if (mt) {
        const unsigned t0 = X86_MEM32(0x46663Cu), t1 = X86_MEM32(0x466640u);
        if (g_navSeq != lastNav || t0 != lastT0 || t1 != lastT1) {
            lastNav = g_navSeq; lastT0 = t0; lastT1 = t1;
            LOGE("MENUTICK 2E40E0 CHANGE n=%u caller=%08X arg=%08X teams=%u/%u nav=%u ui=%08X",
                 mtN++, X86_MEM32(ctx.esp), ctx.ecx, t0, t1, g_navSeq, X86_MEM32(0x480C8Cu));
        }
    }
    {
        static const bool wd = std::getenv("XBE_TRACE_STALL") != nullptr;
        static unsigned wdKey = ~0u, wdCount = 0, wdHit = 0;
        if (wd) {
            const unsigned c78 = X86_MEM32(0x48077Cu);
            const unsigned mm = X86_MEM32(0x480860u);
            const unsigned key = (X86_MEM32(0x466640u) * 131u) ^ X86_MEM32(0x480C8Cu) ^
                                 (mm ? X86_MEM32(mm) : 0u) * 7u ^ (c78 ? X86_MEM32(c78 + 0x18F0u) : 0u) * 17u;
            if (key != wdKey) { wdKey = key; wdCount = 0; wdHit = 0; }
            else if (++wdCount >= 600 && !wdHit) {
                wdHit = 1;
                LOGE("STALL watchdog run=%s ui=%08X teams=%u/%u nav=%u mode=%u state=%u events=%u",
                     g_runId, X86_MEM32(0x480C8Cu), X86_MEM32(0x46663Cu), X86_MEM32(0x466640u),
                     g_navSeq, mm ? X86_MEM32(mm) : 0u, c78 ? X86_MEM32(c78 + 0x18F0u) : 0u, mtN);
            }
        }
    }
    const uint32_t rec0 = X86_MEM32(ctx.esp + 4);
    __imp__sub_002E40E0(ctx, base);
    if (MainMenuShown() && IsSelectLabel(base, rec0)) DrawExitLabel(ctx, base, rec0);
}

// Runtime caller trace for the single guest draw emitter 0x222BA0. The HLE draw
// hook shows every guest draw reaches 0x222D61; this hook identifies the UI/game
// caller that submitted the batch. Set XBE_TRACE_DRAW_EMITTER=1.
X86_FUNC(__imp__sub_00222BA0);
X86_FUNC(sub_00222BA0) {
    static const bool trace = std::getenv("XBE_TRACE_DRAW_EMITTER") != nullptr;
    static uint32_t last = 0;
    if (trace) {
        uint32_t ret = X86_MEM32(ctx.esp);
        if (ret != last) { last = ret; LOGE("DRAW222BA0 caller=%08X", ret); }
    }
    // XBE_TRACE_MESHLIST: log the per-entry skip decision of the mesh submit.
    // arg0 = the render context at 0x4825C0, arg1 = the 0x14-byte mesh-list entry.
    // 0x222BA0 skips the entry when entry[+0x11] & 4, and resolves its slot from
    // ctx[+0x14][entry[+8]] (falling back to ctx[+0x18], then 0x4826C0).
    static const bool meshList = std::getenv("XBE_TRACE_MESHLIST") != nullptr;
    if (meshList && g_fldPart == 3u) {
        const uint32_t rc = X86_MEM32(ctx.esp + 4u);
        const uint32_t entry = X86_MEM32(ctx.esp + 8u);
        static uint32_t lastKey = 0;
        static unsigned calls = 0;
        ++calls;
        if (rc != 0x4825C0u || !GuestRam(entry)) {
            if (calls % 4096u == 0)
                LOGE("MESHENTRY 222BA0 n=%u rc=%08X entry=%08X (not traced)", calls, rc, entry);
        } else {
            const uint32_t flags = X86_MEM8(entry + 0x11u);
            const int32_t idx = int16_t(X86_MEM32(entry + 8u) & 0xFFFFu);
            const uint32_t slots = X86_MEM32(rc + 0x14u);
            const uint32_t slotCount = (slots && GuestRam(slots)) ? X86_MEM32(slots) : 0u;
            const uint32_t key = flags ^ (uint32_t(idx) << 8) ^ slots ^ X86_MEM32(rc) ^ slotCount;
            if (key != lastKey || calls % 8192u == 0) {
                lastKey = key;
                LOGE("MESHENTRY 222BA0 n=%u entry=%08X flags=%02X idx=%d e0E=%04X e0=%08X e4=%08X "
                     "rc=%08X batch=%08X slots=%08X slotcount=%u fallback=%08X skipFlag=%d",
                     calls, entry, flags, idx, X86_MEM32(entry + 0xEu) & 0xFFFFu,
                     X86_MEM32(entry), X86_MEM32(entry + 4u), rc, X86_MEM32(rc), slots, slotCount,
                     X86_MEM32(rc + 0x18u), (flags & 4u) ? 1 : 0);
            }
        }
    }
    __imp__sub_00222BA0(ctx, base);
}

X86_FUNC(__imp__sub_00092690);
X86_FUNC(sub_00092690) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        const uint32_t c78 = X86_MEM32(0x48077Cu);
        LOGE("MODEINIT 92690 f481614=%u state=%u flags=%08X", X86_MEM32(0x481614u),
             c78 ? X86_MEM32(c78 + 0x18F0u) : 0, c78 ? X86_MEM32(c78 + 0x18F4u) : 0);
    }
    __imp__sub_00092690(ctx, base);
}
X86_FUNC(__imp__sub_00075B80);
X86_FUNC(sub_00075B80) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        const uint32_t c78 = X86_MEM32(0x48077Cu);
        LOGE("MODEINIT 75B80 f481614=%u state=%u flags=%08X", X86_MEM32(0x481614u),
             c78 ? X86_MEM32(c78 + 0x18F0u) : 0, c78 ? X86_MEM32(c78 + 0x18F4u) : 0);
    }
    __imp__sub_00075B80(ctx, base);
}
X86_FUNC(__imp__sub_00064840);
X86_FUNC(sub_00064840) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    static const bool gevent = std::getenv("XBE_TRACE_GAMEEVENT") != nullptr;
    const uint32_t before = trace ? X86_MEM32(0x481614u) : 0;
    const uint32_t caller = trace ? X86_MEM32(ctx.esp) : 0;
    if (gevent) LOGE("SCENESTART 64840 enter arg=%02X gate=%08X caller=%08X teams=%u/%u",
                     X86_MEM8(ctx.esp + 4), before, caller,
                     X86_MEM32(0x46663Cu), X86_MEM32(0x466640u));
    __imp__sub_00064840(ctx, base);
    {
        const uint32_t after = X86_MEM32(0x481614u);
        LogGateWrite("0x64840/64872", before, after, caller, base);
    }
    if (trace) {
        const uint32_t after = X86_MEM32(0x481614u);
        if (before != after) LOGE("FLAGSET 64840 caller=%08X %u->%u", caller, before, after);
    }
    if (gevent) LOGE("SCENESTART 64840 leave gate=%08X teams=%u/%u",
                     X86_MEM32(0x481614u), X86_MEM32(0x46663Cu), X86_MEM32(0x466640u));
}
// Live shared-render diagnostics: 0x9AB70 is the per-frame world/scene render
// called after the mode frame; the field callbacks dispatch inside it.
X86_FUNC(__imp__sub_0009AB70);
X86_FUNC(sub_0009AB70) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        static uint32_t last = 0xFFFFFFFFu;
        const uint32_t c78 = X86_MEM32(0x48077Cu);
        const uint32_t st = c78 ? X86_MEM32(c78 + 0x18F0u) : 0;
        const uint32_t fl = c78 ? X86_MEM32(c78 + 0x18F4u) : 0;
        const uint32_t modeMgr = X86_MEM32(0x480860u);
        const uint32_t mode = modeMgr ? X86_MEM32(modeMgr) : 0;
        const uint32_t f614 = X86_MEM32(0x481614u);
        const uint32_t tuple = (mode << 24) | (st << 16) | (f614 << 8);
        if (tuple != last) {
            last = tuple;
            static uint32_t sceneN = 0;
            const uint32_t team0 = X86_MEM32(0x46663Cu);
            const uint32_t team1 = X86_MEM32(0x466640u);
            const uint32_t rtbl = X86_MEM32(0x4808D8u);
            LOGE("RENDER 9AB70 n=%u mode=%u state=%u flags=%08X f481614=%u f3C7444=%u teams=%u/%u c6=%02X/%02X",
                 sceneN++, mode, st, fl, f614, X86_MEM32(0x3C7444u), team0, team1,
                 X86_MEM8(rtbl + 6u), X86_MEM8(rtbl + 7u));
            if (g_navSeq != g_obsSeq) {
                g_obsSeq = g_navSeq;
                LOGE("TEAMSEL selection_observed run=%s seq=%u teams=%u/%u mode=%u state=%u",
                     g_runId, g_obsSeq, team0, team1, mode, st);
            }
        }
    }
    __imp__sub_0009AB70(ctx, base);
}
X86_FUNC(__imp__sub_001F2490);
X86_FUNC(sub_001F2490) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t before = X86_MEM32(0x481614u);
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_001F2490(ctx, base);
    const uint32_t after = X86_MEM32(0x481614u);
    if (trace && before != after) LOGE("FLAGSET 1F2490 %u->%u", before, after);
    LogGateWrite("0x1F2490", before, after, caller, base);
}
X86_FUNC(__imp__sub_001F24B0);
X86_FUNC(sub_001F24B0) {
    const uint32_t before = X86_MEM32(0x481614u);
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_001F24B0(ctx, base);
    const uint32_t after = X86_MEM32(0x481614u);
    LogGateWrite("0x1F24B0", before, after, caller, base);
}
// Stadium object constructor: ebp = the caller's config pointer. Log the words
// that gate the optional secondary model (config+8, config+0x34) and the caller.
X86_FUNC(__imp__sub_0012C0E0);
X86_FUNC(sub_0012C0E0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        const uint32_t ret = X86_MEM32(ctx.esp);
        const uint32_t cfg = X86_MEM32(ctx.esp + 4u);
        LOGI("STADCFG caller=%08X cfg=%08X v0=%08X v4=%08X v8=%08X vC=%08X v34=%08X",
             ret, cfg, cfg ? X86_MEM32(cfg) : 0u, cfg ? X86_MEM32(cfg + 4u) : 0u,
             cfg ? X86_MEM32(cfg + 8u) : 0u, cfg ? X86_MEM32(cfg + 0xCu) : 0u,
             cfg ? X86_MEM32(cfg + 0x34u) : 0u);
    }
    __imp__sub_0012C0E0(ctx, base);
}

X86_FUNC(__imp__sub_0012C0B0);
X86_FUNC(sub_0012C0B0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        static uint32_t last = 0xFFFFFFFFu, n = 0;
        ++n;
        const uint32_t f = X86_MEM32(0x481614u);
        if (f != last || n % 197u == 0) { last = f; LOGE("FIELD CB 12C0B0 n=%u f481614=%u", n, f); }
    }
    __imp__sub_0012C0B0(ctx, base);
}
X86_FUNC(__imp__sub_00092AE0);
X86_FUNC(sub_00092AE0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        static uint32_t last = 0xFFFFFFFFu, n = 0;
        ++n;
        const uint32_t f = X86_MEM32(0x481614u);
        if (f != last || n % 197u == 0) { last = f; LOGE("MODE2 92AE0 n=%u f481614=%u", n, f); }
    }
    __imp__sub_00092AE0(ctx, base);
}
X86_FUNC(__imp__sub_00075C80);
X86_FUNC(sub_00075C80) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        static uint32_t last = 0xFFFFFFFFu, n = 0;
        ++n;
        const uint32_t f = X86_MEM32(0x481614u);
        if (f != last || n % 197u == 0) { last = f; LOGE("MODE3 75C80 n=%u f481614=%u", n, f); }
    }
    __imp__sub_00075C80(ctx, base);
}
X86_FUNC(__imp__sub_0025C880);
X86_FUNC(sub_0025C880) {
    static const bool trace = std::getenv("XBE_TRACE_UIMATRIX") != nullptr;
    const bool card = trace && X86_MEM32(ctx.esp) == 0x2175B8u;
    __imp__sub_0025C880(ctx, base);
    if (card) {
        float f[16];
        for (int i = 0; i < 16; ++i) { uint32_t w = X86_MEM32(ctx.eax + i * 4u); std::memcpy(&f[i], &w, 4); }
        LOGE("UICARD 25C880 m=%08X [%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f]",
             ctx.eax, double(f[0]), double(f[1]), double(f[2]), double(f[3]), double(f[4]), double(f[5]),
             double(f[6]), double(f[7]), double(f[8]), double(f[9]), double(f[10]), double(f[11]),
             double(f[12]), double(f[13]), double(f[14]), double(f[15]));
    }
}
X86_FUNC(__imp__sub_00244000);
X86_FUNC(sub_00244000) {
    static const bool trace = std::getenv("XBE_TRACE_UIMATRIX") != nullptr;
    if (trace && X86_MEM32(ctx.esp) == 0x2175AAu) {
        auto fl = [base](uint32_t a) { uint32_t w = X86_MEM32(a); float f; std::memcpy(&f, &w, 4); return double(f); };
        LOGE("UICARD 244000 pos (%.3f, %.3f, %.3f)", fl(ctx.esp + 4), fl(ctx.esp + 8), fl(ctx.esp + 0xCu));
    }
    __imp__sub_00244000(ctx, base);
}
X86_FUNC(__imp__sub_00244150);
X86_FUNC(sub_00244150) {
    static const bool trace = std::getenv("XBE_TRACE_UIMATRIX") != nullptr;
    static int c150 = 0;
    if (trace && X86_MEM32(ctx.esp) == 0x2175B3u) {
        const uint32_t m = X86_MEM32(ctx.esp + 4);
        if (m && (++c150 % 61) == 0) {
            float f[16];
            for (int i = 0; i < 16; ++i) { uint32_t w = X86_MEM32(m + i * 4u); std::memcpy(&f[i], &w, 4); }
            LOGE("UICARD 244150 t scale=(%.3f,%.3f) pos=(%.1f,%.1f) m=%08X", double(f[0]), double(f[4]), double(f[12]), double(f[13]), m);
        }
    }
    __imp__sub_00244150(ctx, base);
}
X86_FUNC(__imp__sub_001C63C0);
X86_FUNC(sub_001C63C0) {
    static const bool trace = std::getenv("XBE_TRACE_UIMATRIX") != nullptr;
    static int n = 0;
    ++n;
    if (trace && (n < 3 || (n >= 200 && n < 210))) {
        const uint32_t esi = ctx.esi;
        auto fl = [base](uint32_t a) { uint32_t w = X86_MEM32(a); float f; std::memcpy(&f, &w, 4); return double(f); };
        const uint32_t edi = esi ? X86_MEM32(esi + 0x84u) : 0u;
        LOGE("UICARD obj %08X h20=%08X inner %08X f50=%08X s=(%.3f,%.3f,%.3f) pos=(%.3f,%.3f,%.3f)",
             esi, esi ? X86_MEM32(esi + 0x20u) : 0u, edi, esi ? X86_MEM32(esi + 0x50u) : 0u,
             fl(esi + 0x5Cu), fl(esi + 0x60u), fl(esi + 0x64u),
             fl(esi + 0x74u), fl(esi + 0x78u), fl(esi + 0x7Cu));
        if (edi) {
            float f[16];
            for (int i = 0; i < 16; ++i) { uint32_t w = X86_MEM32(edi + 0x20u + i * 4u); std::memcpy(&f[i], &w, 4); }
            LOGE("UICARD inner m [%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f]",
                 double(f[0]), double(f[1]), double(f[2]), double(f[3]), double(f[4]), double(f[5]),
                 double(f[6]), double(f[7]), double(f[8]), double(f[9]), double(f[10]), double(f[11]),
                 double(f[12]), double(f[13]), double(f[14]), double(f[15]));
        }
    }
    __imp__sub_001C63C0(ctx, base);
}
X86_FUNC(__imp__sub_00243960);
X86_FUNC(sub_00243960) {
    static const bool trace = std::getenv("XBE_TRACE_UIMATRIX") != nullptr;
    if (trace && X86_MEM32(ctx.esp) == 0x2220BBu) {
        const uint32_t src = X86_MEM32(ctx.esp + 4);
        static uint32_t n = 0;
        if (++n <= 40 && src) {
            float m[16];
            for (int i = 0; i < 16; ++i) { uint32_t w = X86_MEM32(src + i * 4u); std::memcpy(&m[i], &w, 4); }
            LOGE("UIMATRIX n=%u src=%08X [%.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f | %.3f %.3f %.3f %.3f]",
                 n, src, double(m[0]), double(m[1]), double(m[2]), double(m[3]),
                 double(m[4]), double(m[5]), double(m[6]), double(m[7]),
                 double(m[8]), double(m[9]), double(m[10]), double(m[11]),
                 double(m[12]), double(m[13]), double(m[14]), double(m[15]));
        }
    }
    __imp__sub_00243960(ctx, base);
}
// Flag-setter traces for [0x481614] (field batch reset gate).
X86_FUNC(__imp__sub_0010CC00);
X86_FUNC(sub_0010CC00) {
    static const bool trace = std::getenv("XBE_TRACE_FLAGSET") != nullptr;
    const uint32_t before = X86_MEM32(0x481614u);
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_0010CC00(ctx, base);
    const uint32_t after = X86_MEM32(0x481614u);
    if (trace && before != after) LOGE("FLAGSET 10CC00 caller=%08X %u->%u gate=%08X", caller, before, after, X86_MEM32(0x481614u));
    LogGateWrite("0x10CC00", before, after, caller, base);
}
// Field batch-gate diagnostics (dupe-derived): [0x481614] (world start) + [0x3C7444]
// gate the 0x222990 reset -> 0x2228B0 begin -> 0x2225A0 batch check in 0x20D200/0x1FB370.
X86_FUNC(__imp__sub_0020D200);
X86_FUNC(sub_0020D200) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        LOGE("FIELDGATE 20D200 f481614=%08X f3C7444=%08X batch=%08X",
             X86_MEM32(0x481614u), X86_MEM32(0x3C7444u), X86_MEM32(0x4823DCu));
        // The eight stadium parts carry their models at [part+0x60]; the optional
        // secondary model is [obj+0x250]. Log the whole set when it changes.
        const uint32_t obj = ctx.ebx;
        uint32_t key = obj;
        for (uint32_t off : {0x20u, 0x1A0u, 0x260u, 0x310u, 0x3C0u, 0x470u, 0x520u, 0x5D0u})
            key = key * 31u + X86_MEM32(obj + off + 0x60u);
        key = key * 31u + X86_MEM32(obj + 0x250u);
        static uint32_t lastKey = 0;
        if (key != lastKey) {
            lastKey = key;
            LOGI("STADPARTS obj=%08X sec=%08X p20=%08X p1A0=%08X p260=%08X p310=%08X p3C0=%08X p470=%08X p520=%08X p5D0=%08X",
                 obj, X86_MEM32(obj + 0x250u),
                 X86_MEM32(obj + 0x20u + 0x60u), X86_MEM32(obj + 0x1A0u + 0x60u),
                 X86_MEM32(obj + 0x260u + 0x60u), X86_MEM32(obj + 0x310u + 0x60u),
                 X86_MEM32(obj + 0x3C0u + 0x60u), X86_MEM32(obj + 0x470u + 0x60u),
                 X86_MEM32(obj + 0x520u + 0x60u), X86_MEM32(obj + 0x5D0u + 0x60u));
        }
    }
    __imp__sub_0020D200(ctx, base);
}

// Field-object per-slot loader: -1/-2 disabled, 0x24D310 read may fail, and only
// a bare 'TMdl' payload installs a model; every other case leaves the slot NULL.
X86_FUNC(__imp__sub_001FAD70);
X86_FUNC(sub_001FAD70) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t holder = trace ? ctx.esi : 0;
    const uint32_t mgr = trace ? ctx.ecx : 0;
    const uint32_t idx = holder ? X86_MEM32(holder + 0xCu) : 0;
    __imp__sub_001FAD70(ctx, base);
    if (trace) {
        const uint32_t model = holder ? X86_MEM32(holder + 0x14u) : 0;
        const uint32_t magic = model ? X86_MEM32(model) : 0;
        static uint32_t lastKey = 0;
        static unsigned n = 0;
        const uint32_t key = holder ^ (idx << 8) ^ model;
        if (key != lastKey || n % 600u == 0) {
            lastKey = key;
            ++n;
            LOGI("FIELDLOAD slot=%08X idx=%08X mgr=%08X model=%08X magic=%08X",
                 holder, idx, mgr, model, magic);
        }
    }
}
// FLDOBJ part renderer: eax = part index (0..9), ecx = object base; slot record
// = obj + part*0x170 + 0x18 and its +0x14 must be nonzero or the part is skipped.
X86_FUNC(__imp__sub_001FB270);
X86_FUNC(sub_001FB270) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        const uint32_t part = ctx.eax;
        const uint32_t obj = ctx.ecx;
        g_fldPart = part;
        g_fldObj = obj;
        const uint32_t slot = obj + part * 0x170u + 0x18u;
        const uint32_t model = X86_MEM32(slot + 0x14u);
        static uint32_t last[16] = {};
        if (part < 16u && last[part] != model) {
            last[part] = model;
            LOGI("PARTS part=%u obj=%08X slot=%08X model=%08X magic=%08X",
                 part, obj, slot, model, model ? X86_MEM32(model) : 0u);
        }
    }
    __imp__sub_001FB270(ctx, base);
}
X86_FUNC(__imp__sub_001FB370);
X86_FUNC(sub_001FB370) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (trace) {
        const uint32_t eng = X86_MEM32(0x48077Cu);
        const uint32_t state = eng ? X86_MEM32(eng + 0x18F0u) : 0;
        const uint32_t flags = eng ? X86_MEM32(eng + 0x18F4u) : 0;
        LOGE("FIELDGATE 1FB370 f481614=%08X f3C7444=%08X batch=%08X engstate=%08X flags=%08X",
             X86_MEM32(0x481614u), X86_MEM32(0x3C7444u), X86_MEM32(0x4823DCu), state, flags);
        // XBE_VK_GATE_CAPTURE: request a frame capture at the first flash that
        // happens while the world/play flag (0x13B6D0 sets 2|4) is live. The
        // backend consumes XBE_VK_STEP_TRIGGER once, at the next Present.
        static const bool gateCapture = std::getenv("XBE_VK_GATE_CAPTURE") != nullptr;
        static uint32_t lastGate = 0, flashN = 0;
        const uint32_t gate = X86_MEM32(0x481614u);
        if (gate && !lastGate) ++flashN;
        lastGate = gate;
        // XBE_VK_GATE_FLASH=<n> picks which gate flash to capture (2 = the
        // mode-2/kickoff entry in the natural route, where the FLDOBJ batch runs).
        static const uint32_t wantFlash = [] {
            const char* v = std::getenv("XBE_VK_GATE_FLASH");
            return v ? uint32_t(std::strtoul(v, nullptr, 10)) : 0u;
        }();
        if (gateCapture && gate && (wantFlash == 0 || flashN == wantFlash)) {
            gpu::RequestGateShot();
        }
    }
    __imp__sub_001FB370(ctx, base);
}
X86_FUNC(__imp__sub_002225A0);
X86_FUNC(sub_002225A0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t arg = trace ? X86_MEM32(ctx.esp + 4) : 0;
    if (trace && arg) LOGE("FIELDGATE 2225A0 arg=%08X c=%08X f4=%08X", arg,
                            X86_MEM32(arg + 0xCu), X86_MEM32(arg + 4u));
    __imp__sub_002225A0(ctx, base);
    if (trace) { static uint32_t last = 0xFFFFFFFFu; if (ctx.eax != last) { last = ctx.eax; LOGE("FIELDGATE 2225A0 ret=%u", ctx.eax & 0xFFu); } }
}
X86_FUNC(__imp__sub_002228B0);
X86_FUNC(sub_002228B0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t arg = trace ? X86_MEM32(ctx.esp + 4) : 0;
    const uint32_t caller = trace ? X86_MEM32(ctx.esp) : 0;
    const uint32_t oldv = trace && arg ? X86_MEM32(arg + 0xCu) : 0;
    __imp__sub_002228B0(ctx, base);
    if (trace && arg) LOGE("BATCH 2228B0 caller=%08X batch=%08X c_old=%08X c_new=%08X f4=%08X",
                           caller, arg, oldv, X86_MEM32(arg + 0xCu), X86_MEM32(arg + 4u));
}
X86_FUNC(__imp__sub_00222990);
X86_FUNC(sub_00222990) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t arg = trace ? X86_MEM32(ctx.esp + 4) : 0;
    const uint32_t caller = trace ? X86_MEM32(ctx.esp) : 0;
    const uint32_t oldv = trace && arg ? X86_MEM32(arg + 0xCu) : 0;
    __imp__sub_00222990(ctx, base);
    if (trace && arg) LOGE("BATCH 222990 caller=%08X batch=%08X c_old=%08X c_new=%08X f4=%08X",
                           caller, arg, oldv, X86_MEM32(arg + 0xCu), X86_MEM32(arg + 4u));
}
// Push-buffer record/replay trace (XBE_TRACE_PUSHREC). The field batch records
// its draws once (0x23CD0 redirects the game's push context at [0x31A58] into
// the batch buffer) and replays them every later frame (0x222950 -> 0x23A30,
// which appends the recorded segment and a trailing jump word through 0x1DFE0).
// 0x222540 ends a recording when batch[+0xC] == 0 (fresh) and otherwise only
// reserves space through 0x246F0. Log-only.
static void PushRecBatch(const char* tag, uint32_t batch, uint32_t caller, uint8_t* base) {
    if (!batch) { LOGE("PUSHREC %s caller=%08X batch=%08X (null)", tag, caller, batch); return; }
    const uint32_t idx = X86_MEM32(batch);
    const uint32_t buf = X86_MEM32(batch + 0x10u);
    const uint32_t slot = X86_MEM32(batch + 0x14u + (idx & 3u) * 4u);
    LOGE("PUSHREC %s caller=%08X batch=%08X idx=%u f4=%08X c=%08X buf=%08X bufsize=%08X "
         "bufbase=%08X bufoff=%08X slot=%08X f20=%08X f24=%08X f30=%08X",
         tag, caller, batch, idx, X86_MEM32(batch + 4u), X86_MEM32(batch + 0xCu), buf,
         buf ? X86_MEM32(buf + 0xCu) : 0u, buf ? X86_MEM32(buf + 4u) : 0u,
         buf ? X86_MEM32(buf + 0x10u) : 0u, slot, X86_MEM32(batch + 0x20u),
         X86_MEM32(batch + 0x24u), X86_MEM32(batch + 0x30u));
}
X86_FUNC(__imp__sub_00222540);
X86_FUNC(sub_00222540) {
    static const bool trace = std::getenv("XBE_TRACE_PUSHREC") != nullptr;
    const uint32_t batch = trace ? X86_MEM32(ctx.esp + 4u) : 0u;
    if (trace) PushRecBatch("222540 enter", batch, X86_MEM32(ctx.esp), base);
    __imp__sub_00222540(ctx, base);
    if (trace) PushRecBatch("222540 exit", batch, X86_MEM32(ctx.esp), base);
}
X86_FUNC(__imp__sub_00222950);
X86_FUNC(sub_00222950) {
    static const bool trace = std::getenv("XBE_TRACE_PUSHREC") != nullptr;
    const uint32_t batch = trace ? X86_MEM32(ctx.esp + 4u) : 0u;
    if (trace) PushRecBatch("222950 enter", batch, X86_MEM32(ctx.esp), base);
    __imp__sub_00222950(ctx, base);
    if (trace) PushRecBatch("222950 exit", batch, X86_MEM32(ctx.esp), base);
}
// Host-side record/replay of the field/stadium batches (see hle::rec in the SDK).
// 0x23CD0 starts a recording, 0x23D40 ends it, 0x23A30 replays it. The replay no
// longer emits the guest's segment records through 0x1DFE0: the host list for
// that buffer base is executed instead.
// Host-side record/replay of the push-buffer batches (SDK hle::rec). On by default:
// the HLE'd D3D8 never writes method words into a redirected push context, so without it
// every replayed batch (the stadium and field) draws nothing. XBE_PUSHREC_HOST=0 turns it
// off; the hooks then pass through to the original functions.
static bool PushRecHost() {
    static const bool on = [] { const char* v = std::getenv("XBE_PUSHREC_HOST"); return !(v && v[0] == '0'); }();
    return on;
}
X86_FUNC(__imp__sub_00023CD0);
X86_FUNC(sub_00023CD0) {
    static const bool trace = std::getenv("XBE_TRACE_PUSHREC") != nullptr;
    const uint32_t buf = X86_MEM32(ctx.esp + 4u);
    const uint32_t bufbase = buf ? X86_MEM32(buf + 4u) : 0u;
    if (trace) LOGE("PUSHREC 23CD0 begin buf=%08X bufbase=%08X", buf, bufbase);
    if (PushRecHost()) d3d::RecBegin(bufbase);
    __imp__sub_00023CD0(ctx, base);
    if (trace) LOGE("PUSHREC 23CD0 after ctx=%08X cursor=%08X flags=%08X", X86_MEM32(0x31A58u),
                    X86_MEM32(X86_MEM32(0x31A58u)), X86_MEM32(X86_MEM32(0x31A58u) + 8u));
}
X86_FUNC(__imp__sub_00023D40);
X86_FUNC(sub_00023D40) {
    static const bool trace = std::getenv("XBE_TRACE_PUSHREC") != nullptr;
    __imp__sub_00023D40(ctx, base);
    if (!PushRecHost() && !trace) return;
    const uint32_t ctxp = X86_MEM32(0x31A58u);
    const uint32_t recbuf = ctxp ? X86_MEM32(ctxp + 0x34Cu) : 0u;
    const uint32_t bufbase = recbuf ? X86_MEM32(recbuf + 4u) : 0u;
    if (PushRecHost()) {
        d3d::RecEnd(bufbase);
        // a small, valid, nonzero recorded size: the replay branch is taken and any
        // guest-side copy stays bounded
        if (recbuf) X86_MEM32(recbuf + 0xCu) = 0x420u;
    }
    if (trace)
        LOGE("PUSHREC 23D40 done recbuf=%08X base=%08X size=%08X", recbuf, bufbase,
             recbuf ? X86_MEM32(recbuf + 0xCu) : 0u);
}
X86_FUNC(__imp__sub_00023A30);
X86_FUNC(sub_00023A30) {
    if (!PushRecHost()) { __imp__sub_00023A30(ctx, base); return; }
    const uint32_t buf = X86_MEM32(ctx.esp + 4u);
    const uint32_t bufbase = buf ? X86_MEM32(buf + 4u) : 0u;
    uint32_t calls = 0, draws = 0;
    const bool ok = d3d::RecReplay(ctx, bufbase, &calls, &draws);
    if (std::getenv("XBE_TRACE_PUSHREC"))
        LOGE("REPLAY base=%08X calls=%u draws=%u%s", bufbase, calls, draws, ok ? "" : " REPLAY_EMPTY");
    // stdcall ret 8 without the guest segment emission (no 0x1DFE0 copy)
    ::kernel::Return(ctx, 0, 2);
}

// 0x1DFE0(ctx+0x1808 in ecx, &segment, offset): copies the recorded chunk list
// into the main push context and writes the trailing jump word. Log the copy
// length and destination so a garbage recorded size can be shown to be harmless
// or not.
X86_FUNC(__imp__sub_0001DFE0);
X86_FUNC(sub_0001DFE0) {
    static const bool trace = std::getenv("XBE_TRACE_PUSHREC") != nullptr;
    if (trace) {
        const uint32_t arg0 = ctx.ecx;
        const uint32_t seg = X86_MEM32(ctx.esp + 4u);
        const uint32_t off = X86_MEM32(ctx.esp + 8u);
        if (GuestRam(seg)) {
            uint32_t chunks = 0, total = 0, dmin = 0xFFFFFFFFu, dmax = 0;
            const uint32_t walk0 = X86_MEM32(seg);
            const uint32_t destBias = X86_MEM32(seg + 4u);
            const uint32_t jumpAt = X86_MEM32(seg + 8u);
            const uint32_t phys = X86_MEM32(seg + 0xCu);
            uint32_t walk = walk0;
            for (uint32_t i = 0; i < 64u && GuestRam(walk) && X86_MEM32(walk) != 0xFFFFFFFFu; ++i) {
                const uint32_t size = X86_MEM32(walk);
                const uint32_t dest = X86_MEM32(walk + 4u) + destBias;
                ++chunks;
                total += size;
                if (dest < dmin) dmin = dest;
                if (dest + size > dmax) dmax = dest + size;
                walk += 8u + size;
            }
            LOGE("PUSHREC 1DFE0 arg0=%08X seg=%08X off=%08X list=%08X destbias=%08X jumpat=%08X "
                 "phys=%08X chunks=%u copy_bytes=%u dest=[%08X,%08X) walk_end=%08X",
                 arg0, seg, off, walk0, destBias, jumpAt, phys, chunks, total,
                 dmin == 0xFFFFFFFFu ? 0u : dmin, dmax, walk);
        } else {
            LOGE("PUSHREC 1DFE0 arg0=%08X seg=%08X off=%08X (segment not in guest RAM)",
                 arg0, seg, off);
        }
    }
    __imp__sub_0001DFE0(ctx, base);
}

// Runtime caller trace for the indexed-mesh submitter 0x215930. The emitter
// hook above only shows the batch emitter; this shows which scene path submits
// the meshes. Set XBE_TRACE_MESH_CALLER=1; log-only, deduped by caller.
X86_FUNC(__imp__sub_00215930);
X86_FUNC(sub_00215930) {
    static const bool trace = std::getenv("XBE_TRACE_MESH_CALLER") != nullptr;
    static uint32_t last = 0;
    if (trace) {
        uint32_t ret = X86_MEM32(ctx.esp);
        if (ret != last) { last = ret; LOGE("MESH215930 caller=%08X", ret); }
    }
    // XBE_TRACE_MESHDUMP=1: per-submission dump of the caller, the part object,
    // its model pointer and the model magic, so a present-but-skipped field
    // part can be told apart from one that never enters the submission loop.
    static const bool dump = std::getenv("XBE_TRACE_MESHDUMP") != nullptr;
    if (dump) {
        static unsigned n = 0;
        const uint32_t part = ctx.esi;
        const uint32_t model = part ? X86_MEM32(part + 0x60u) : 0;
        const uint32_t magic = model ? X86_MEM32(model) : 0;
        if (++n % 200u == 0)
            LOGE("MESHDUMP n=%u caller=%08X part=%08X model=%08X magic=%08X sel=%08X",
                 n, X86_MEM32(ctx.esp), part, model, magic,
                 part ? X86_MEM32(part + 4u) : 0);
    }
    __imp__sub_00215930(ctx, base);
}

// 0x1F24D0 sets the field-gate mode flag [0x3C7444] = eax. Called indirectly
// through the 0x4B05A8 table; log the caller and value. XBE_TRACE_FIELDGATE.
X86_FUNC(__imp__sub_001F24D0);
X86_FUNC(sub_001F24D0) {
    static const bool trace = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    const uint32_t caller = trace ? X86_MEM32(ctx.esp) : 0;
    const uint32_t value = trace ? ctx.eax : 0;
    __imp__sub_001F24D0(ctx, base);
    if (trace) LOGE("BATCHFLAG set f3C7444=%08X caller=%08X", value & 0xFFu, caller);
}

// 0x222E70 is the final mesh submit every renderer funnels through. Log the
// caller transitions and the first two stack arguments, so the submitter of the
// first draws of a frame (128 ground / 24 aux) can be named from the same run
// as a step capture. XBE_TRACE_SUBMIT=1; log-only.
X86_FUNC(__imp__sub_00222E70);
X86_FUNC(sub_00222E70) {
    static const bool trace = std::getenv("XBE_TRACE_SUBMIT") != nullptr;
    if (trace) {
        static uint32_t last = 0, n = 0;
        const uint32_t ret = X86_MEM32(ctx.esp);
        ++n;
        if (ret != last || n % 400u == 0) {
            last = ret;
            LOGE("SUBMIT222E70 n=%u caller=%08X a4=%08X a8=%08X esi=%08X edi=%08X",
                 n, ret, X86_MEM32(ctx.esp + 4u), X86_MEM32(ctx.esp + 8u), ctx.esi, ctx.edi);
        }
    }
    // XBE_TRACE_MESHLIST: dump the pending mesh list 0x222E70 walks. The list
    // pointer is [0x4825C4], its count is [list+4] and each entry is 0x14 bytes
    // at [list+0] + i*0x14; 0x222BA0 then submits (or skips) each entry.
    static const bool meshList = std::getenv("XBE_TRACE_MESHLIST") != nullptr;
    if (meshList && g_fldPart == 3u) {
        const uint32_t caller = X86_MEM32(ctx.esp);
        const uint32_t list = X86_MEM32(0x4825C4u);
        static uint32_t lastKey = 0;
        static unsigned calls = 0;
        ++calls;
        const bool sane = GuestRam(list);
        const uint32_t count = sane ? X86_MEM32(list + 4u) : 0u;
        const uint32_t entries = sane ? X86_MEM32(list) : 0u;
        const bool entriesOk = sane && GuestRam(entries) && count <= 64u &&
                               entries + count * 0x14u < 0x84000000u;
        const uint32_t n = entriesOk ? (count < 16u ? count : 16u) : 0u;
        uint32_t key = caller ^ (count << 8) ^ list ^ entries;
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t e = entries + i * 0x14u;
            key = key * 31u + X86_MEM32(e) + (X86_MEM32(e + 4u) << 3) +
                  X86_MEM32(e + 8u) + (X86_MEM32(e + 0x10u) << 5);
        }
        if (key != lastKey || calls % 4096u == 0) {
            lastKey = key;
            LOGE("MESHLIST 222E70 n=%u caller=%08X list=%08X base=%08X count=%u sane=%d entries=%u",
                 calls, caller, list, entries, count, sane ? 1 : 0, entriesOk ? 1 : 0);
            for (uint32_t i = 0; i < n; ++i) {
                const uint32_t e = entries + i * 0x14u;
                LOGE("MESHLIST  entry[%u]=%08X e0=%08X e4=%08X idx=%d e0C=%08X e0E=%04X "
                     "e10=%04X flags=%02X e12=%04X",
                     i, e, X86_MEM32(e), X86_MEM32(e + 4u),
                     int16_t(X86_MEM32(e + 8u) & 0xFFFFu), X86_MEM32(e + 0xCu),
                     X86_MEM32(e + 0xEu) & 0xFFFFu, X86_MEM32(e + 0x10u) & 0xFFFFu,
                     X86_MEM32(e + 0x10u) >> 24, X86_MEM32(e + 0x12u) & 0xFFFFu);
            }
        }
    }
    __imp__sub_00222E70(ctx, base);
}

// Model loader 0x1F2D30(path, flags) returns a handle; the scene loads from the
// path table at 0x3C75A0 (index 0 fields.xbm, 1 fieldlines.xbm, 2 stadium.xbm).
// Set XBE_TRACE_MODELS=1 to log each path and returned handle. Log-only.
X86_FUNC(__imp__sub_001F2D30);
X86_FUNC(sub_001F2D30) {
    static const bool trace = std::getenv("XBE_TRACE_MODELS") != nullptr;
    const uint32_t path = X86_MEM32(ctx.esp + 4);
    __imp__sub_001F2D30(ctx, base);
    if (trace) {
        char buf[64]; unsigned i = 0;
        if (path) {
            for (; i + 1 < sizeof(buf); i++) {
                const char c = char(X86_MEM8(path + i));
                if (!c) break;
                buf[i] = (c >= 32 && c < 127) ? c : '?';
            }
        }
        buf[i] = 0;
        LOGI("MODEL path=%08X handle=%08X '%s'", path, ctx.eax, buf);
    }
}

// Start-chain probes: 0x160900 event handler (event 0x80000013 -> 0x160030),
// 0x160030 commits teams and jumps to 0x37460, which installs the 0x381084 game descriptor.
X86_FUNC(__imp__sub_00160900);
X86_FUNC(sub_00160900) {
    static const bool trace = std::getenv("XBE_TRACE_START2") != nullptr;
    if (trace) LOGE("START2 160900 event=%08X caller=%08X", ctx.eax, X86_MEM32(ctx.esp));
    __imp__sub_00160900(ctx, base);
}
X86_FUNC(__imp__sub_00160030);
X86_FUNC(__imp__sub_00037B00);
X86_FUNC(__imp__sub_00037460);
X86_FUNC(__imp__sub_00038560);
X86_FUNC(__imp__sub_0016F6B0);
X86_FUNC(__imp__sub_000374B0);
X86_FUNC(__imp__sub_000377F0);
X86_FUNC(sub_00160030) {
    static const bool trace = std::getenv("XBE_TRACE_START2") != nullptr;
    static const bool engine_trace = std::getenv("XBE_TRACE_ENGINE") != nullptr;
    uint32_t engine = X86_MEM32(0x48077C);
    if (trace) LOGE("START2 160030 caller=%08X", X86_MEM32(ctx.esp));
    if (engine_trace && engine) LOGE("ENGINE 160030 enter state=%u flags=%08X", X86_MEM32(engine + 0x18F0), X86_MEM32(engine + 0x18F4));
    __imp__sub_00160030(ctx, base);
    if (engine_trace && engine) LOGE("ENGINE 160030 leave state=%u flags=%08X", X86_MEM32(engine + 0x18F0), X86_MEM32(engine + 0x18F4));
}
X86_FUNC(__imp__sub_00037460);
X86_FUNC(__imp__sub_0016F6B0);
X86_FUNC(sub_00037460) {
    static const bool trace = std::getenv("XBE_TRACE_START2") != nullptr;
    if (trace) LOGE("START2 37460 caller=%08X", X86_MEM32(ctx.esp));
    __imp__sub_00037460(ctx, base);
}

X86_FUNC(__imp__sub_00160030);
X86_FUNC(__imp__sub_00037B00);
X86_FUNC(__imp__sub_00037460);
X86_FUNC(__imp__sub_0016F6B0);
X86_FUNC(__imp__sub_000374B0);
X86_FUNC(__imp__sub_000377F0);

X86_FUNC(__imp__sub_00160030);
X86_FUNC(__imp__sub_00037B00);
X86_FUNC(__imp__sub_00037460);
X86_FUNC(__imp__sub_0016F6B0);
X86_FUNC(__imp__sub_000374B0);
X86_FUNC(__imp__sub_000377F0);



// Team Select events (XBE_TRACE_TEAMSEL).
X86_FUNC(__imp__sub_00161B10);
X86_FUNC(sub_00161B10) {
    static const bool tsel = std::getenv("XBE_TRACE_TEAMSEL") != nullptr;
    const uint32_t event = ctx.ecx;
    if (tsel && event == 0x80000006u) {
        LOGE("TEAMSEL confirm_ready run=%s ret=%08X a1=%08X a2=%08X a3=%08X ecx=%08X "
             "teams=%u/%u nav=%u ui=%08X",
             g_runId, X86_MEM32(ctx.esp), X86_MEM32(ctx.esp + 4), X86_MEM32(ctx.esp + 8),
             X86_MEM32(ctx.esp + 12), ctx.ecx, X86_MEM32(0x46663Cu), X86_MEM32(0x466640u),
             g_navSeq, X86_MEM32(0x480C8Cu));
    }
    __imp__sub_00161B10(ctx, base);
    if (tsel && (event == 0x8000000Du || event == 0x8000000Eu)) {
        g_navTeams0 = X86_MEM32(0x46663Cu);
        g_navTeams1 = X86_MEM32(0x466640u);
        g_navSeq = g_navSeq + 1;
        LOGE("TEAMSEL step run=%s seq=%u event=%08X teams=%u/%u",
             g_runId, g_navSeq, event, g_navTeams0, g_navTeams1);
    }
    if (tsel && event == 0x80000006u) {
        LOGE("TEAMSEL committed run=%s teams=%u/%u nav=%u",
             g_runId, X86_MEM32(0x46663Cu), X86_MEM32(0x466640u), g_navSeq);
    }
}

X86_FUNC(__imp__sub_00037410);
X86_FUNC(sub_00037410) {
    static const bool trace = std::getenv("XBE_TRACE_QUEUE") != nullptr;
    if (trace) LOGE("QUEUE 37410 ENTER latch=%08X count=%u d0=%08X d1=%08X", X86_MEM32(0x444668u), X86_MEM8(0x480703u), X86_MEM32(0x49A800u), X86_MEM32(0x49A804u));
    __imp__sub_00037410(ctx, base);
    if (trace) LOGE("QUEUE 37410 LEAVE latch=%08X count=%u d0=%08X d1=%08X", X86_MEM32(0x444668u), X86_MEM8(0x480703u), X86_MEM32(0x49A800u), X86_MEM32(0x49A804u));
}

// Task queue probes: 0x49A800 is the descriptor array, 0x480703 the byte count, 0x397D0 the
// walker. 0x38C00 is the Play Now step; 0x444680 is its completion flag.
X86_FUNC(__imp__sub_000397D0);
X86_FUNC(sub_000397D0) {
    static const bool trace = std::getenv("XBE_TRACE_QUEUE") != nullptr;
    if (trace)
        LOGE("QUEUE 397D0 count=%u d0=%08X d1=%08X d2=%08X flag=%u", X86_MEM8(0x480703u),
             X86_MEM32(0x49A800u), X86_MEM32(0x49A804u), X86_MEM32(0x49A808u),
             X86_MEM32(0x444680u));
    if (StartGameTrace()) {
        static uint32_t last_caller = 0;
        const uint32_t c = X86_MEM32(ctx.esp);
        if (c != last_caller) {
            last_caller = c;
            LOGE("STARTGAME 397D0 caller=%08X", c);
        }
    }
    __imp__sub_000397D0(ctx, base);
}
// UIStudio screen data: 0x256B10 loads a screen blob, 0x256E60 activates a screen.
// These are read-only traces for the data-driven front end. UIStudio+0x38 is the screen
// record count, +0x3C the array of 0x14-byte records (group/screen at +4/+6, object at +0x10).
// UIStudio screen blobs are relocated by 0x255A90. Their root header is
// {count,array} x 4; the 0x254F40 walker uses the first group array and the
// 8-byte node array at +0x18/+0x1C. Dump enough of one screen to map widgets.
void DumpUIScreen(uint8_t* base, uint32_t obj) {
    if (!obj) return;
    auto readable = [](uint32_t p) { return p >= 0x80000000u && p < 0x84000000u; };
    if (!readable(obj)) return;
    LOGE("UISTUDIO TREE obj=%08X hdr %08X %08X %08X %08X %08X %08X %08X %08X",
         obj, X86_MEM32(obj), X86_MEM32(obj + 4), X86_MEM32(obj + 8), X86_MEM32(obj + 12),
         X86_MEM32(obj + 16), X86_MEM32(obj + 20), X86_MEM32(obj + 24), X86_MEM32(obj + 28));
    uint32_t n0 = X86_MEM32(obj), p0 = X86_MEM32(obj + 4);
    if (!readable(p0)) return;
    for (uint32_t i = 0; i < n0 && i < 8; ++i) {
        uint32_t r = p0 + i * 0x14u;
        LOGE("UISTUDIO TREE g%u %08X %08X %08X %08X %08X", i, X86_MEM32(r), X86_MEM32(r + 4),
             X86_MEM32(r + 8), X86_MEM32(r + 12), X86_MEM32(r + 16));
        uint32_t na = X86_MEM32(r + 4), pa = X86_MEM32(r + 8);
        if (!readable(pa)) continue;
        for (uint32_t j = 0; j < na && j < 6; ++j) {
            uint32_t q = pa + j * 0xCu;
            LOGE("UISTUDIO TREE  g%u.a%u %08X %08X %08X", i, j, X86_MEM32(q), X86_MEM32(q + 4), X86_MEM32(q + 8));
            uint32_t nb = X86_MEM32(q + 4), pb = X86_MEM32(q + 8);
            if (!readable(pb)) continue;
            for (uint32_t k = 0; k < nb && k < 6; ++k) {
                uint32_t z = pb + k * 8u;
                LOGE("UISTUDIO TREE   g%u.a%u.n%u %08X %08X", i, j, k, X86_MEM32(z), X86_MEM32(z + 4));
            }
        }
    }
    uint32_t n3 = X86_MEM32(obj + 24), p3 = X86_MEM32(obj + 28);
    if (!readable(p3)) return;
    for (uint32_t i = 0; i < n3 && i < 8; ++i) {
        uint32_t r = p3 + i * 8u;
        LOGE("UISTUDIO TREE n%u %08X %08X", i, X86_MEM32(r), X86_MEM32(r + 4));
    }
}

// UIStudio screen load 0x256DB0(studio, group, screen, flags, arg5). Log the
// group/screen pair on every load under XBE_TRACE_UISTUDIO to see which screens
// the route actually activates (the field-scene screen is group 0xB/screen 0x13,
// loaded by 0x6FCDD).
X86_FUNC(__imp__sub_00256DB0);
X86_FUNC(sub_00256DB0) {
    static const bool trace = std::getenv("XBE_TRACE_UISTUDIO") != nullptr;
    if (trace) LOGE("UISTUDIO LOAD 256DB0 group=%u screen=%u flags=%08X caller=%08X",
                    X86_MEM32(ctx.esp + 8u), X86_MEM32(ctx.esp + 0xCu),
                    X86_MEM32(ctx.esp + 0x10u), X86_MEM32(ctx.esp));
    __imp__sub_00256DB0(ctx, base);
}
X86_FUNC(__imp__sub_00256B10);
X86_FUNC(sub_00256B10) {
    static const bool trace = std::getenv("XBE_TRACE_UISTUDIO") != nullptr;
    uint32_t studio = X86_MEM32(ctx.esp + 4);
    uint32_t arg1 = X86_MEM32(ctx.esp + 8);
    uint32_t arg2 = X86_MEM32(ctx.esp + 12);
    if (trace) LOGE("UISTUDIO LOAD enter studio=%08X arg1=%08X arg2=%08X", studio, arg1, arg2);
    __imp__sub_00256B10(ctx, base);
    if (trace && studio) {
        uint32_t count = X86_MEM32(studio + 0x38u);
        uint32_t array = X86_MEM32(studio + 0x3Cu);
        LOGE("UISTUDIO LOAD leave studio=%08X count=%u array=%08X", studio, count, array);
        for (uint32_t i = 0; i < count && i < 16; ++i) {
            uint32_t r = array + i * 0x14u;
            uint32_t g = X86_MEM32(r + 4) & 0xFFFFu, sc = X86_MEM32(r + 6) & 0xFFFFu;
            uint32_t obj = X86_MEM32(r + 0x10u);
            if (g == 1u || sc == 1u || (arg1 & 0xFFFFu) == g || (arg2 & 0xFFFFu) == sc) {
                LOGE("UISTUDIO REC [%u] group=%u screen=%u loaded=%u obj=%08X hdr=%08X %08X %08X %08X",
                     i, g, sc, X86_MEM32(r + 0xC) & 0xFFu, obj,
                     obj ? X86_MEM32(obj) : 0, obj ? X86_MEM32(obj + 4) : 0,
                     obj ? X86_MEM32(obj + 8) : 0, obj ? X86_MEM32(obj + 0xC) : 0);
                if (g == 0u && (sc == 1u || sc == 3u)) DumpUIScreen(base, obj);
                if (g == 1u && sc == 0u) {
                    LOGE("UISRATE studio54=%08X studio58=%08X obj54=%08X obj58=%08X obj60=%08X",
                         X86_MEM32(studio + 0x54u), X86_MEM32(studio + 0x58u),
                         obj ? X86_MEM32(obj + 0x54u) : 0, obj ? X86_MEM32(obj + 0x58u) : 0,
                         obj ? X86_MEM32(obj + 0x60u) : 0);
                }
            }
        }
    }
}
X86_FUNC(__imp__sub_00256E60);
X86_FUNC(sub_00256E60) {
    static const bool trace = std::getenv("XBE_TRACE_UISTUDIO") != nullptr;
    uint32_t studio = X86_MEM32(ctx.esp + 4);
    uint32_t activate = X86_MEM32(ctx.esp + 8) & 0xFFu;
    uint32_t group = X86_MEM32(ctx.esp + 12) & 0xFFFFu;
    uint32_t screen = X86_MEM32(ctx.esp + 16) & 0xFFFFu;
    if (trace) LOGE("UISTUDIO ACTIVATE studio=%08X activate=%u group=%u screen=%u", studio, activate, group, screen);
    __imp__sub_00256E60(ctx, base);
    if (trace && studio) {
        uint32_t active = X86_MEM32(studio + 0x30u);
        LOGE("UISTUDIO ACTIVATE leave active=%d count=%u", int32_t(active), X86_MEM32(studio + 0x38u));
    }
}

// UIStudio event evaluator 0x255640 (read-only). Entries are {u16 key, u16 type, u32 target}:
// key bit15 marks a type-keyed action, type 0xFFFF recurses to a node-record index. Logs the
// Practice Setup (group1/screen0) args, gate, table hits, and one runtime dump of the Y scripts.
X86_FUNC(__imp__sub_00255640);
X86_FUNC(sub_00255640) {
    static const bool trace = std::getenv("XBE_TRACE_UIS_RATE_EVAL") != nullptr;
    if (trace) {
        uint32_t a[10];
        for (int i = 0; i < 10; ++i) a[i] = X86_MEM32(ctx.esp + 4 + i * 4);
        const uint32_t studio = a[0], rec = a[1], node = a[3];
        auto inm = [](uint32_t p) { return p >= 0x80000000u && p < 0x84000000u; };
        const uint32_t g = inm(rec) ? (X86_MEM32(rec + 4) & 0xFFFFu) : 0xFFFFFFFFu;
        const uint32_t sc = inm(rec) ? (X86_MEM32(rec + 6) & 0xFFFFu) : 0xFFFFFFFFu;
        if (g == 1u && sc == 0u) {
            const uint32_t table = inm(rec) ? X86_MEM32(rec + 0x10u) : 0;
            uint32_t nd = 0, nd4 = 0, nd60 = 0, ec = 0, ep = 0;
            if (inm(table) && node < 256u) {
                const uint32_t nrec = X86_MEM32(table + 4) + node * 0x14u;
                if (inm(nrec)) {
                    nd = X86_MEM32(nrec);
                    ec = X86_MEM32(nrec + 0xC);
                    ep = X86_MEM32(nrec + 0x10);
                    if (inm(nd)) { nd4 = X86_MEM32(nd + 4); nd60 = X86_MEM32(nd + 0x60); }
                }
            }
            const uint32_t evt = a[9];
            const bool gate = (nd4 != 0u && nd60 != 0u) ||
                evt == 0xFFFFFFF6u || evt == 0xFFFFFFF7u || evt == 0xFFFFFFFEu ||
                evt == 0xFFFFFFFDu || evt == 0xFFFFFFF8u || evt == 0xFFFFFFFCu ||
                evt == 0xFFFFFFFBu || evt == 0xFFFFFFF5u;
            LOGE("UIRATE studio=%08X rec=%08X g=%u s=%u node=%u a3=%08X a5=%08X a6=%08X a7=%08X a8=%08X evt=%08X gate=%d base=%08X nd=%08X nd4=%08X nd60=%08X ec=%u ep=%08X",
                 studio, rec, g, sc, node, a[2], a[4], a[5], a[6], a[7], evt, int(gate), table, nd, nd4, nd60, ec, ep);
            if (inm(ep) && ec < 4096u) {
                const uint32_t evt16 = evt & 0xFFFFu, a5_16 = a[5] & 0xFFFFu;
                for (uint32_t i = 0; i < ec && i < 64u; ++i) {
                    const uint32_t e = ep + i * 8u, d0 = X86_MEM32(e), d1 = X86_MEM32(e + 4);
                    const uint32_t key = d0 & 0xFFFFu, type = d0 >> 16;
                    if (type == 0xFFFFu)
                        LOGE("UIRATE REC %u key=%04X target=%u", i, key, d1);
                    else if ((key & 0x8000u) && (type == evt16 || type == a5_16))
                        LOGE("UIRATE HIT15 %u key=%04X type=%04X target=%08X", i, key, type, d1);
                }
            }
            static uint32_t dumped = 0;
            if (inm(table)) {
                static const uint32_t sites[2] = {0x134D7u, 0xE3CEu};
                for (int s = 0; s < 2; ++s) {
                    const uint32_t addr = table + sites[s];
                    if (!(dumped & (1u << s)) && inm(addr) && addr + 32u < 0x84000000u) {
                        dumped |= 1u << s;
                        LOGE("UISDUMP site=%05X addr=%08X", sites[s], addr);
                        for (int k = 0; k < 8; ++k)
                            LOGE("UISDUMP +%05X %08X %08X", sites[s] + k * 8u,
                                 X86_MEM32(addr + k * 8u), X86_MEM32(addr + k * 8u + 4u));
                    }
                }
            }
        }
        else if (inm(rec) && g == 11u) {
            const uint32_t base11 = X86_MEM32(rec + 0x10u);
            uint32_t nd11 = 0, ec11 = 0, ep11 = 0;
            if (inm(base11) && node < 256u) {
                const uint32_t nrec = X86_MEM32(base11 + 4) + node * 0x14u;
                if (inm(nrec)) {
                    nd11 = X86_MEM32(nrec);
                    ec11 = X86_MEM32(nrec + 0xC);
                    ep11 = X86_MEM32(nrec + 0x10);
                }
            }
            static uint32_t lastsig = 0xFFFFFFFFu;
            const uint32_t evt11 = a[9];
            const uint32_t sig = (sc << 16) ^ evt11 ^ (node * 0x10001u);
            if (sig != lastsig) {
                lastsig = sig;
                LOGE("UIRATE11 s=%u node=%u evt=%08X base=%08X nd=%08X ec=%u ep=%08X", sc, node, evt11, base11, nd11, ec11, ep11);
                if (inm(ep11) && ec11 < 4096u) {
                    const uint32_t evt16 = evt11 & 0xFFFFu, a5_16 = a[5] & 0xFFFFu;
                    for (uint32_t i = 0; i < ec11 && i < 64u; ++i) {
                        const uint32_t e = ep11 + i * 8u, d0 = X86_MEM32(e), d1 = X86_MEM32(e + 4);
                        const uint32_t key = d0 & 0xFFFFu, type = d0 >> 16;
                        if (type == 0xFFFFu)
                            LOGE("UIRATE11 REC %u key=%04X target=%u", i, key, d1);
                        else if ((key & 0x8000u) && (type == evt16 || type == a5_16))
                            LOGE("UIRATE11 HIT15 %u key=%04X type=%04X target=%08X", i, key, type, d1);
                    }
                }
            }
        }
    }
    __imp__sub_00255640(ctx, base);
}

// UIStudio screen-data relocation 0x255A90. Diagnostic prompt for the still-open
// c01_s03 rec0/slot layer. Capture the pointer passed by the screen-data callback, the
// original header, then the relocated group/rec0/slot/node arrays. Env-gated and read-only
// apart from the original relocation itself.
X86_FUNC(__imp__sub_00255A90);
X86_FUNC(sub_00255A90) {
    static const bool trace = std::getenv("XBE_TRACE_UIS_RELOC") != nullptr;
    uint32_t root = ctx.eax;
    if (!trace || root < 0x80000000u || root >= 0x84000000u) {
        __imp__sub_00255A90(ctx, base);
        return;
    }
    uint32_t h[8];
    for (int i = 0; i < 8; ++i) h[i] = X86_MEM32(root + i * 4);
    uint32_t raw_slots[64] = {};
    uint32_t slot_targets[64] = {};
    uint32_t slot_rec0_idx[64] = {};
    if (h[4] && h[5]) {
        for (uint32_t i = 0; i < h[4] && i < 64; ++i) {
            uint32_t raw = X86_MEM32(root + h[5] + i * 4);
            raw_slots[i] = raw;
            uint32_t t = root + raw;
            slot_targets[i] = t;
            slot_rec0_idx[i] = (t >= 0x80000000u && t < 0x84000000u) ? X86_MEM32(t) : 0xFFFFFFFFu;
        }
    }
    LOGE("UISRELOC enter root=%08X caller=%08X hdr=%08X %08X %08X %08X %08X %08X %08X %08X",
         root, X86_MEM32(ctx.esp), h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
    __imp__sub_00255A90(ctx, base);
    uint32_t g[8];
    for (int i = 0; i < 8; ++i) g[i] = X86_MEM32(root + i * 4);
    LOGE("UISRELOC leave hdr=%08X %08X %08X %08X %08X %08X %08X %08X",
         g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[7]);
    auto readable = [](uint32_t p) { return p >= 0x80000000u && p < 0x84000000u; };
    if (readable(g[1]) && g[0]) {
        for (uint32_t i = 0; i < g[0] && i < 8; ++i) {
            uint32_t r = g[1] + i * 0x14u;
            LOGE("UISRELOC group[%u] sub=%08X count=%u ptr=%08X handlers=%u hptr=%08X",
                 i, X86_MEM32(r), X86_MEM32(r + 4), X86_MEM32(r + 8),
                 X86_MEM32(r + 12), X86_MEM32(r + 16));
            uint32_t n = X86_MEM32(r + 4), p = X86_MEM32(r + 8);
            if (readable(p)) {
                for (uint32_t j = 0; j < n && j < 8; ++j)
                    LOGE("UISRELOC  child[%u.%u]=%08X", i, j, X86_MEM32(p + j * 4));
            }
            uint32_t hn = X86_MEM32(r + 12), hp = X86_MEM32(r + 16);
            if (readable(hp) && i < 4) {
                for (uint32_t j = 0; j < hn && j < 40; ++j) {
                    uint32_t z = hp + j * 8u;
                    uint32_t ctl = X86_MEM16(z), wild = X86_MEM16(z + 2), dat = X86_MEM32(z + 4);
                    LOGE("UISRELOC  handler[%u.%u]=%04X %04X %08X", i, j, ctl, wild, dat);
                    if (g[0] == 0x4Eu && ctl == 0x8000u && readable(dat)) {
                        char ab[32] = {};
                        for (unsigned q = 0; q < 31; ++q) {
                            char cc = char(X86_MEM8(dat + q));
                            if (!cc) break;
                            ab[q] = (cc >= 32 && cc < 127) ? cc : '.';
                        }
                        LOGE("UISACT group=%u h=%u wild=%04X dat=%08X bytes=%08X %08X %08X %08X '%s'",
                             i, j, wild, dat, X86_MEM32(dat), X86_MEM32(dat + 4),
                             X86_MEM32(dat + 8), X86_MEM32(dat + 12), ab);
                        static const bool cmd = std::getenv("XBE_TRACE_UIS_CMD") != nullptr;
                        if (cmd && i == 0u && j == 22u && dat > 0x54u) {
                            uint32_t start = dat - 0x54u;
                            LOGE("UISCMD base=%08X stream_start=%08X handler=%08X", g[1], start, dat);
                            for (uint32_t row = 0; row < 0x100u; row += 16u) {
                                char line[128];
                                int n = 0;
                                for (uint32_t k = 0; k < 16u; ++k) {
                                    n += std::snprintf(line + n, sizeof(line) - n, "%02X ",
                                                       X86_MEM8(start + row + k));
                                }
                                LOGE("UISCMD %08X %s", start + row, line);
                            }
                        }
                    }
                }
            }
        }
    }
    if (readable(g[3]) && g[2]) {
        for (uint32_t i = 0; i < g[2] && i < 8; ++i) {
            uint32_t r = g[3] + i * 0xCu;
            LOGE("UISRELOC rec0[%u]=%08X %08X %08X", i, X86_MEM32(r), X86_MEM32(r + 4), X86_MEM32(r + 8));
        }
    }
    static const bool rec0trace = std::getenv("XBE_TRACE_UIS_REC0") != nullptr;
    if (rec0trace && readable(g[3]) && g[2] && g[0] == 0x4Eu && g[2] == 0x78u) {
        for (uint32_t i = 0; i < g[2]; ++i) {
            uint32_t r = g[3] + i * 0xCu;
            uint32_t sp = X86_MEM32(r + 8);
            char buf[48] = {};
            if (readable(sp)) {
                for (unsigned k = 0; k < 47; ++k) {
                    char c = char(X86_MEM8(sp + k));
                    if (!c) break;
                    buf[k] = (c >= 32 && c < 127) ? c : '.';
                }
            }
            LOGE("UISREC0 [%u] type=%08X flags=%08X str=%08X '%s'", i,
                 X86_MEM32(r), X86_MEM32(r + 4), sp, buf);
        }
    }
    if (readable(g[5]) && g[4]) {
        for (uint32_t i = 0; i < g[4] && i < 64; ++i) {
            uint32_t t = slot_targets[i];
            LOGE("UISRELOC slot[%u] raw=%08X target=%08X pre0=%08X post0=%08X fields=%08X %08X",
                 i, i < 64 ? raw_slots[i] : 0, t, i < 64 ? slot_rec0_idx[i] : 0,
                 (t >= 0x80000000u && t < 0x84000000u) ? X86_MEM32(t) : 0,
                 (t >= 0x80000000u && t < 0x84000000u) ? X86_MEM32(t + 4) : 0,
                 (t >= 0x80000000u && t < 0x84000000u) ? X86_MEM32(t + 8) : 0);
        }
    }
    if (readable(g[7]) && g[6]) {
        for (uint32_t i = 0; i < g[6] && i < 8; ++i) {
            uint32_t r = g[7] + i * 8u;
            LOGE("UISRELOC node[%u]=%08X %08X", i, X86_MEM32(r), X86_MEM32(r + 4));
        }
    }
}

// State-machine trace hooks. Log-only: never write +0x18F0/+0x18F4 or call transitions.
X86_FUNC(__imp__sub_0004D090);
X86_FUNC(__imp__sub_0004D0D0);
X86_FUNC(__imp__sub_0004D130);
X86_FUNC(__imp__sub_0004D190);
X86_FUNC(__imp__sub_0004DA20);
X86_FUNC(__imp__sub_0004DC80);
X86_FUNC(__imp__sub_0004DCB0);
X86_FUNC(__imp__sub_0004E170);
X86_FUNC(__imp__sub_0004E0A0);
X86_FUNC(__imp__sub_001CB280);
X86_FUNC(__imp__sub_00038560);
X86_FUNC(__imp__sub_00085440);
X86_FUNC(__imp__sub_001F5C90);

static bool StateTrace() { static const bool on = std::getenv("XBE_TRACE_STATE") != nullptr; return on; }
// Engine phase-flag bit setters (0x4DC80/0x4DCB0) and the state-4 world renderer.
// XBE_TRACE_FLAGBITS=1 logs the requested bit, caller and resulting engine flags;
// this is how we find which path sets bit 0x80 (the 0x4D5B0 2->4 gate).
static bool FlagBitsTrace() { static const bool on = std::getenv("XBE_TRACE_FLAGBITS") != nullptr; return on; }

// Log-only mode-manager probes. 0x361660 holds 11 {enter, update, exit}
// records; 0x7BA00 switches records and 0x7B990 dispatches an update when
// the GameLoop's timing accumulator supplies work. Keep pointer reads bounded
// so an uninitialized or unexpected guest pointer cannot fault the tracer.
static bool ModeTrace() { static const bool on = std::getenv("XBE_TRACE_MODE") != nullptr; return on; }
static bool ModeReadable(uint32_t addr, uint32_t size) {
    const uint64_t end = uint64_t(addr) + size;
    return (addr >= 0x10000u && end <= 0x4A47A0u) ||
           (addr >= 0x80000000u && end <= 0x84000000u);
}
static uint32_t ModeRead32(uint8_t* base, uint32_t addr) {
    return ModeReadable(addr, 4) ? X86_MEM32(addr) : 0xFFFFFFFFu;
}
static uint32_t ModeRead8(uint8_t* base, uint32_t addr) {
    return ModeReadable(addr, 1) ? X86_MEM8(addr) : 0xFFFFFFFFu;
}
static bool Phase1Trace() { static const bool on = std::getenv("XBE_TRACE_PHASE1") != nullptr; return on; }
static uint64_t Phase1Ms() {
    static const int64_t origin = kernel::Now100ns();
    return uint64_t((kernel::Now100ns() - origin) / 10000);
}
static void LogGateWrite(const char* tag, uint32_t before, uint32_t after, uint32_t caller, uint8_t* base) {
    static const bool on = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (!on || before == after) return;
    const uint32_t mgr = X86_MEM32(0x480860u);
    const uint32_t mode = ModeRead32(base, mgr);
    const uint32_t tbl = X86_MEM32(0x4808D8u);
    LOGE("GATEWRITE %s t=%llu caller=%08X gate=%u->%u mode=%u c6=%02X/%02X",
         tag, (unsigned long long)Phase1Ms(), caller, before, after, mode,
         ModeRead8(base, tbl + 6u), ModeRead8(base, tbl + 7u));
}
static void LogCtrlAssign(const char* tag, const uint32_t c6Before[2], uint32_t caller, uint8_t* base) {
    static const bool on = std::getenv("XBE_TRACE_FIELDGATE") != nullptr;
    if (!on) return;
    const uint32_t tbl = X86_MEM32(0x4808D8u);
    const uint32_t devs = X86_MEM32(tbl);
    const uint32_t count = ModeRead8(base, tbl + 4u);
    uint32_t st[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    for (uint32_t i = 0; i < count && i < 4; ++i) st[i] = ModeRead8(base, devs + i * 4u);
    LOGE("%s t=%llu caller=%08X c6=%02X/%02X->%02X/%02X status=%02X/%02X/%02X/%02X count=%u",
         tag, (unsigned long long)Phase1Ms(), caller, c6Before[0], c6Before[1],
         ModeRead8(base, tbl + 6u), ModeRead8(base, tbl + 7u), st[0], st[1], st[2], st[3], count);
}
static uint32_t g_phase1_last_func = 0;
static uint32_t g_phase1_last_150c00 = 0xFFFFFFFFu;
static bool g_init150960 = false;
static uint32_t g_init150960_152c40_ret = 0xFFFFFFFFu;
static uint32_t g_init150960_152c40_calls = 0;
static uint32_t g_init150960_242880_ret = 0xFFFFFFFFu;
static uint32_t g_init150960_242880_calls = 0;
static uint16_t g_init150960_fcw0 = 0, g_init150960_fcw1 = 0;
struct Phase1Tuple {
    uint32_t phase, stage, mode, modeidx, c90, c90state, eng, engstate, flags;
    uint32_t obj, state, p20, p21, p22, p23, p24, p25, p26;
};
static Phase1Tuple Phase1Read(uint8_t* base) {
    Phase1Tuple t{};
    t.phase = X86_MEM32(0x448238u);
    t.stage = X86_MEM32(0x44823Cu);
    t.mode = X86_MEM32(0x480860u);
    t.modeidx = ModeRead32(base, t.mode);
    t.c90 = X86_MEM32(0x480C90u);
    t.c90state = ModeRead32(base, t.c90 + 0x2Cu);
    t.eng = X86_MEM32(0x48077Cu);
    t.engstate = ModeRead32(base, t.eng + 0x18F0u);
    t.flags = ModeRead32(base, t.eng + 0x18F4u);
    t.obj = X86_MEM32(0x480C8Cu);
    t.state = ModeRead32(base, t.obj);
    t.p20 = ModeRead8(base, t.obj + 0x20u);
    t.p21 = ModeRead8(base, t.obj + 0x21u);
    t.p22 = ModeRead8(base, t.obj + 0x22u);
    t.p23 = ModeRead8(base, t.obj + 0x23u);
    t.p24 = ModeRead8(base, t.obj + 0x24u);
    t.p25 = ModeRead8(base, t.obj + 0x25u);
    t.p26 = ModeRead8(base, t.obj + 0x26u);
    return t;
}
static bool operator!=(const Phase1Tuple& a, const Phase1Tuple& b) {
    return a.phase != b.phase || a.stage != b.stage || a.mode != b.mode ||
           a.modeidx != b.modeidx || a.c90 != b.c90 || a.c90state != b.c90state ||
           a.eng != b.eng || a.engstate != b.engstate || a.flags != b.flags ||
           a.obj != b.obj || a.state != b.state || a.p20 != b.p20 ||
           a.p21 != b.p21 || a.p22 != b.p22 || a.p23 != b.p23 ||
           a.p24 != b.p24 || a.p25 != b.p25 || a.p26 != b.p26;
}
static void Phase1LogTuple(uint8_t* base, const char* tag) {
    static bool have = false;
    static Phase1Tuple last{};
    const Phase1Tuple t = Phase1Read(base);
    if (!have || t != last) {
        LOGE("P1 %s t=%llu last=%08X phase=%08X stage=%08X mode=%08X modeidx=%08X "
             "c90=%08X c90state=%08X eng=%08X engstate=%08X flags=%08X bit4=%u "
             "obj=%08X state=%08X p20=%02X p21=%02X p22=%02X p23=%02X p24=%02X p25=%02X p26=%02X",
             tag, (unsigned long long)Phase1Ms(), g_phase1_last_func,
             t.phase, t.stage, t.mode, t.modeidx, t.c90, t.c90state,
             t.eng, t.engstate, t.flags, (t.flags >> 4) & 1u,
             t.obj, t.state, t.p20, t.p21, t.p22, t.p23, t.p24, t.p25, t.p26);
        last = t;
        have = true;
    }
}
static void Phase1Note(uint32_t addr) {
    if (Phase1Trace()) g_phase1_last_func = addr;
}
static uint32_t ModeField16(uint8_t* base, uint32_t object, uint32_t offset) {
    return ModeReadable(object, offset + 2u) ? X86_MEM16(object + offset) : 0xFFFFFFFFu;
}
static uint32_t ModeField32(uint8_t* base, uint32_t object, uint32_t offset) {
    return ModeReadable(object, offset + 4u) ? X86_MEM32(object + offset) : 0xFFFFFFFFu;
}

// Log the writers of the vector used by one large mode-2 quad. These hooks
// observe the guest's values; they do not alter its fade or rendering state.
static bool FieldAlphaTrace() { static const bool on = std::getenv("XBE_TRACE_FIELD_ALPHA") != nullptr; return on; }
static void LogFieldAlpha(uint8_t* base, const char* source, uint32_t caller, uint32_t calls, uint32_t before) {
    const uint32_t settings = ModeRead32(base, 0x480854u), scene = ModeRead32(base, 0x48084Cu);
    const uint32_t special = ModeRead32(base, 0x480808u), mgr = ModeRead32(base, 0x480860u);
    LOGI("FIELDALPHA %s caller=%08X calls=%u mode=%08X alpha=%08X->%08X value=%08X step=%08X "
         "scene=%08X scene1c=%08X settings=%08X settings4d=%02X settings2c=%08X settings3c=%08X special22=%02X",
         source, caller, calls, ModeField32(base, mgr, 0), before, ModeRead32(base, 0x3CABB4u),
         ModeRead32(base, 0x48229Cu), ModeRead32(base, 0x4822A0u), scene, ModeField32(base, scene, 0x1Cu),
         settings, ModeRead8(base, settings + 0x4Du), ModeField32(base, settings, 0x2Cu),
         ModeField32(base, settings, 0x3Cu), ModeRead8(base, special + 0x22u));
}
X86_FUNC(__imp__sub_001FB6C0);
X86_FUNC(sub_001FB6C0) {
    if (!FieldAlphaTrace()) return __imp__sub_001FB6C0(ctx, base);
    static uint32_t calls = 0;
    const uint32_t caller = X86_MEM32(ctx.esp), before = X86_MEM32(0x3CABB4u);
    __imp__sub_001FB6C0(ctx, base);
    LogFieldAlpha(base, "1FB6C0", caller, ++calls, before);
}
X86_FUNC(__imp__sub_001FB880);
X86_FUNC(sub_001FB880) {
    if (!FieldAlphaTrace()) return __imp__sub_001FB880(ctx, base);
    static uint32_t calls = 0;
    const uint32_t caller = X86_MEM32(ctx.esp), before = X86_MEM32(0x3CABB4u);
    __imp__sub_001FB880(ctx, base);
    ++calls;
    if (calls <= 4 || calls % 300u == 0 || before != X86_MEM32(0x3CABB4u))
        LogFieldAlpha(base, "1FB880", caller, calls, before);
}
X86_FUNC(__imp__sub_001FB970);
X86_FUNC(sub_001FB970) {
    if (!FieldAlphaTrace()) return __imp__sub_001FB970(ctx, base);
    static uint32_t calls = 0;
    const uint32_t caller = X86_MEM32(ctx.esp), before = X86_MEM32(0x3CABB4u);
    __imp__sub_001FB970(ctx, base);
    LogFieldAlpha(base, "1FB970", caller, ++calls, before);
}

// Visibility-list tracing for the mode-2 submission question. 0x1F7470 draws
// per-view entries and emits a visibility report; 0x1F7540 polls the reports.
// 0x4E0A0 is the engine state gate that selects the state-4 renderer at
// 0x4D270. XBE_TRACE_VISLIST=1 observes entry flags and counts only.
static bool VisListTrace() { static const bool on = std::getenv("XBE_TRACE_VISLIST") != nullptr; return on; }
// XBE_TRACE_VISLIST_DUMP=1: full 24-byte entries (half a second cadence), so the
// per-view objects can be identified from their pointers and fetched structures.
static bool VisListDump() { static const bool on = std::getenv("XBE_TRACE_VISLIST_DUMP") != nullptr; return on; }

X86_FUNC(__imp__sub_001F7470);
X86_FUNC(sub_001F7470) {
    if (VisListTrace()) {
        static uint32_t calls = 0;
        const uint32_t block = ctx.ebx;
        if (++calls <= 6 || calls % 240u == 0) {
            const uint32_t count = block < 8 ? ModeRead32(base, 0x475458u + block * 4u) : 0;
            char sample[128]; int used = 0; sample[0] = 0;
            for (uint32_t i = 0; i < count && i < 6 && used < int(sizeof(sample)) - 24; i++) {
                const uint32_t entry = 0x474858u + block * 0xC00u + i * 0x18u;
                used += std::snprintf(sample + used, sizeof(sample) - size_t(used), " %u:%u/%u",
                                      i, unsigned(X86_MEM8(entry + 0x14u)), unsigned(X86_MEM8(entry + 0x15u)));
            }
            LOGI("VISLIST draw calls=%u block=%u count=%u visible/pending:%s", calls, block, count, sample);
        }
        if (VisListDump()) {
            static uint32_t dumps = 0;
            const uint32_t block = ctx.ebx;
            const uint32_t count = block < 8 ? ModeRead32(base, 0x475458u + block * 4u) : 0;
            if (++dumps % 240u == 0) {
                for (uint32_t i = 0; i < count && i < 8 && block < 8; i++) {
                    const uint32_t e = 0x474858u + block * 0xC00u + i * 0x18u;
                    LOGI("VISLIST entry blk=%u i=%u d0=%08X d1=%08X d2=%08X d3=%08X d4=%08X d5=%08X",
                         block, i, X86_MEM32(e), X86_MEM32(e + 4u), X86_MEM32(e + 8u),
                         X86_MEM32(e + 0xCu), X86_MEM32(e + 0x10u), X86_MEM32(e + 0x14u));
                }
            }
        }
    }
    __imp__sub_001F7470(ctx, base);
}

X86_FUNC(__imp__sub_001F7540);
X86_FUNC(sub_001F7540) {
    if (VisListTrace()) {
        static uint32_t calls = 0;
        const uint32_t block = ctx.ebx;
        if (++calls <= 6 || calls % 240u == 0) {
            const uint32_t count = block < 8 ? ModeRead32(base, 0x475458u + block * 4u) : 0;
            uint32_t pending = 0, visible = 0, hidden = 0;
            const uint32_t limit = count < 128 ? count : 128;
            for (uint32_t i = 0; i < limit; i++) {
                const uint32_t entry = 0x474858u + block * 0xC00u + i * 0x18u;
                if (X86_MEM8(entry + 0x15u)) pending++;
                if (X86_MEM8(entry + 0x14u)) visible++; else hidden++;
            }
            LOGI("VISLIST poll calls=%u block=%u count=%u pending=%u visible=%u hidden=%u",
                 calls, block, count, pending, visible, hidden);
        }
    }
    __imp__sub_001F7540(ctx, base);
}

X86_FUNC(__imp__sub_0004D270);
X86_FUNC(sub_0004D270) {
    if (FlagBitsTrace()) {
        static uint32_t calls = 0;
        if (++calls <= 8 || calls % 600u == 0) LOGE("FLAGBIT render4D270 calls=%u", calls);
    }
    if (VisListTrace()) {
        static uint32_t calls = 0;
        if (++calls <= 4 || calls % 600u == 0) LOGI("VISLIST render4D270 calls=%u", calls);
    }
    __imp__sub_0004D270(ctx, base);
}

// Resolve the guest's logical audio channel without calling guest code. The
// channel number in the wrapper is a full index, not the low byte of a node ID.
static uint32_t ModeAudioStream(uint8_t* base, uint32_t channel) {
    const uint32_t handle = ModeRead32(base, 0x4851A0u + channel * 36u);
    const uint32_t index = ModeField32(base, handle, 0);
    return index < ModeRead8(base, 0x4388FFu) ? ModeRead32(base, 0x4387F0u + index * 4u) : 0;
}
static void LogModeAudio(uint8_t* base, const char* tag, uint32_t stream, uint32_t caller) {
    const uint32_t node = ModeField32(base, stream, 0x11Cu);
    LOGE("MODEAUDIO %s caller=%08X stream=%08X voice=%08X state=%02X count=%u head=%08X tail=%08X "
         "active=%08X node_id=%08X object=%08X pos=%u total=%u queued=%u node20=%08X",
         tag, caller, stream, ModeField32(base, stream, 4),
         ModeReadable(stream, 0x11u) ? X86_MEM8(stream + 0x10u) : 0xFFFFFFFFu,
         ModeField32(base, stream, 0x124u), node, ModeField32(base, stream, 0x120u),
         ModeField32(base, stream, 0x134u), ModeField32(base, node, 0x0Cu),
         ModeField32(base, node, 0x08u), ModeField32(base, node, 0x14u),
         ModeField32(base, node, 0x18u), ModeField32(base, node, 0x1Cu),
         ModeField32(base, node, 0x20u));
    const uint32_t index = ModeField32(base, stream, 8u);
    if (index >= ModeRead8(base, 0x4388FFu)) return;
    const uint32_t descriptor = ModeRead32(base, 0x43958Cu + index * 4u);
    LOGE("MODEAUDIO descriptor index=%u ptr=%08X voice=%08X counters=%u/%u callback=%08X context=%08X format=%08X",
         index, descriptor, ModeField32(base, descriptor, 0),
         ModeField32(base, descriptor, 0x28u), ModeField32(base, descriptor, 0x2Cu),
         ModeField32(base, descriptor, 0x38u), ModeField32(base, descriptor, 0x3Cu),
         ModeField32(base, descriptor, 0x40u));
    if (stream != ModeAudioStream(base, 4)) return;
    // 0x2D19A0 walks two intrusive lists of playback controllers. Bound the
    // diagnostic traversal even if a guest list is malformed or cyclic.
    uint32_t matches = 0;
    for (uint32_t list = 0; list < 2; ++list) {
        uint32_t current = ModeRead32(base, 0x438BD0u + list * 12u);
        for (uint32_t seen = 0; current && seen < 32 && ModeReadable(current, 0x2Cu); ++seen) {
            const uint32_t next = ModeField32(base, current, 0);
            if (ModeField32(base, current, 0x20u) == index) {
                ++matches;
                const uint32_t slot = ModeField16(base, current, 0x0Cu);
                const uint32_t slots = ModeRead32(base, 0x438B2Cu);
                const uint32_t slot_record = slot < 256 && ModeReadable(slots, slot * 0x88u + 0x2Au)
                    ? slots + slot * 0x88u : 0;
                LOGE("MODEAUDIO controller list=%u ptr=%08X buffer=%08X slot=%u len=%u cursor=%u "
                     "slot28=%04X worker=%02X index=%08X target=%u consumed=%u",
                     list, current, ModeField32(base, current, 8u), slot,
                     ModeField32(base, current, 0x14u), ModeField32(base, current, 0x18u),
                     ModeField16(base, slot_record, 0x28u), ModeRead8(base, 0x438BC5u),
                     index, ModeField32(base, current, 0x24u), ModeField32(base, current, 0x28u));
            }
            if (next == current) break;
            current = next;
        }
    }
    if (!matches) LOGE("MODEAUDIO controller index=%u not found in bounded lists", index);
}
static void LogMode(uint8_t* base, const char* tag, uint32_t caller, uint32_t arg, uint32_t requested) {
    const uint32_t mgr = X86_MEM32(0x480860u);
    const uint32_t mode = ModeRead32(base, mgr);
    const uint32_t gate = X86_MEM32(0x48082Cu);
    const uint32_t eng = X86_MEM32(0x48077Cu);
    const uint32_t slot = mode < 11 ? 0x361660u + mode * 12u : 0;
    LOGE("MODE %s caller=%08X arg=%08X requested=%08X mgr=%08X index=%08X pending=%02X next=%08X "
         "gate=%08X gate10e=%02X enter=%08X update=%08X exit=%08X eng=%08X state=%08X flags=%08X",
         tag, caller, arg, requested, mgr, mode, ModeRead8(base, mgr + 4u), ModeRead32(base, mgr + 8u),
         gate, ModeRead8(base, gate + 0x10Eu), ModeRead32(base, slot), ModeRead32(base, slot + 4u),
         ModeRead32(base, slot + 8u), eng, ModeRead32(base, eng + 0x18F0u), ModeRead32(base, eng + 0x18F4u));
}
X86_FUNC(__imp__sub_0007BA00);
X86_FUNC(sub_0007BA00) {
    if (Phase1Trace()) {
        const uint32_t caller = X86_MEM32(ctx.esp), arg = X86_MEM32(ctx.esp + 4u);
        const uint32_t requested = X86_MEM32(ctx.esp + 8u);
        if (requested == 5u)
            LOGE("P1 MODE5 t=%llu caller=%08X arg=%08X last150c00=%08X",
                 (unsigned long long)Phase1Ms(), caller, arg, g_phase1_last_150c00);
    }
    if (!ModeTrace()) return __imp__sub_0007BA00(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), arg = X86_MEM32(ctx.esp + 4u);
    const uint32_t requested = X86_MEM32(ctx.esp + 8u);
    LogMode(base, "7BA00 enter", caller, arg, requested);
    __imp__sub_0007BA00(ctx, base);
    LogMode(base, "7BA00 leave", caller, arg, requested);
}
// The mode manager's update, once a frame while a game runs. The mode is kept for InPlay(), with the time, so a
// game that has ended (no more updates) stops counting.
static std::atomic<int64_t> g_in_play_ms{-1000000};
bool InPlay() { return NowMs() - g_in_play_ms.load(std::memory_order_relaxed) < 500; }
static void NoteInPlay(uint8_t* base) {
    const uint32_t mgr = X86_MEM32(0x480860u), mode = ModeReadable(mgr, 4u) ? ModeRead32(base, mgr) : 0;
    if (mode >= 2u && mode <= 5u) g_in_play_ms.store(NowMs(), std::memory_order_relaxed);
}
X86_FUNC(__imp__sub_0007B990);
X86_FUNC(sub_0007B990) {
    NoteInPlay(base);
    if (Phase1Trace()) Phase1LogTuple(base, "7B990-enter");
    if (!ModeTrace()) {
        __imp__sub_0007B990(ctx, base);
        if (Phase1Trace()) Phase1LogTuple(base, "7B990-leave");
        return;
    }
    static uint32_t calls = 0, last_mode = 0xFFFFFFFFu;
    const uint32_t mgr = X86_MEM32(0x480860u), mode = ModeRead32(base, mgr);
    const uint32_t caller = X86_MEM32(ctx.esp), arg = X86_MEM32(ctx.esp + 4u);
    const uint32_t eng = X86_MEM32(0x48077Cu);
    const uint32_t state = ModeRead32(base, eng + 0x18F0u), flags = ModeRead32(base, eng + 0x18F4u);
    ++calls;
    const bool sample = calls <= 4 || mode != last_mode || calls % 300u == 0;
    if (sample) {
        LOGE("MODE 7B990 call=%u", calls);
        LogMode(base, "7B990 enter", caller, arg, 0xFFFFFFFFu);
    }
    last_mode = mode;
    __imp__sub_0007B990(ctx, base);
    const uint32_t new_mgr = X86_MEM32(0x480860u), new_eng = X86_MEM32(0x48077Cu);
    if (sample || mode != ModeRead32(base, new_mgr) || eng != new_eng ||
        state != ModeRead32(base, new_eng + 0x18F0u) || flags != ModeRead32(base, new_eng + 0x18F4u))
        LogMode(base, "7B990 leave", caller, arg, 0xFFFFFFFFu);
    if (Phase1Trace()) Phase1LogTuple(base, "7B990-leave");
}
static void LogMode1(uint8_t* base, const char* tag, uint32_t calls) {
    const uint32_t special = X86_MEM32(0x480808u);
    LOGE("MODE1 %s calls=%u phase=%08X stage=%08X frame=%u pause=%02X selected=%02X "
         "flags=%08X special=%08X special22=%02X audio=%02X/%02X/%02X",
         tag, calls, X86_MEM32(0x448238u), X86_MEM32(0x44823Cu), X86_MEM32(0x448240u),
          X86_MEM8(0x448249u), X86_MEM8(0x44824Au), X86_MEM32(0x3C476Cu), special,
          ModeRead8(base, special + 0x22u), X86_MEM8(0x4838C8u), X86_MEM8(0x4838C9u), X86_MEM8(0x4838CAu));
    if (calls && calls % 300u == 0 && std::strcmp(tag, "update leave") == 0) {
        const uint32_t stream = ModeAudioStream(base, 4);
        if (ModeReadable(stream, 0x128u) && ModeField32(base, stream, 0x124u) != 0)
            LogModeAudio(base, "mode-sample", stream, 0);
    }
}
X86_FUNC(__imp__sub_000682B0);
X86_FUNC(sub_000682B0) {
    if (!ModeTrace()) return __imp__sub_000682B0(ctx, base);
    static uint32_t calls = 0;
    const uint32_t phase = X86_MEM32(0x448238u), stage = X86_MEM32(0x44823Cu);
    ++calls;
    const bool sample = calls <= 4 || calls % 300u == 0;
    if (sample) LogMode1(base, "update enter", calls);
    __imp__sub_000682B0(ctx, base);
    if (sample || phase != X86_MEM32(0x448238u) || stage != X86_MEM32(0x44823Cu)) {
        if (!sample) LOGE("MODE1 transition before phase=%08X stage=%08X", phase, stage);
        LogMode1(base, "update leave", calls);
    }
}
X86_FUNC(__imp__sub_001D9580);
X86_FUNC(sub_001D9580) {
    if (!ModeTrace()) return __imp__sub_001D9580(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), index = X86_MEM32(ctx.esp + 4u) & 0xFFu;
    __imp__sub_001D9580(ctx, base);
    if (caller >= 0x682B0u && caller < 0x692E0u) {
        static uint32_t calls[256] = {}, last[256] = {};
        const uint32_t value = ctx.eax & 0xFFu, n = ++calls[index];
        if (n <= 4 || value != last[index] || n % 300u == 0) {
            LOGE("MODE1 1D9580 caller=%08X index=%u call=%u result=%u handle=%08X audio=%02X/%02X/%02X",
                 caller, index, n, value, X86_MEM32(0x4851A0u + index * 36u),
                 X86_MEM8(0x4838C8u), X86_MEM8(0x4838C9u), X86_MEM8(0x4838CAu));
            if (index == 3 || index == 4)
                LogModeAudio(base, "poll", ModeAudioStream(base, index), caller);
        }
        last[index] = value;
    }
}
// Observe the shared channel's enqueue and consumption callback, without
// changing the queue or assuming that a long-lived item is erroneous.
X86_FUNC(__imp__sub_002CBB70);
X86_FUNC(sub_002CBB70) {
    if (!ModeTrace()) return __imp__sub_002CBB70(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), index = X86_MEM32(ctx.esp + 4u);
    const uint32_t handle = X86_MEM32(0x485230u);
    const bool target = index == ModeField32(base, handle, 0);
    const uint32_t arg2 = X86_MEM32(ctx.esp + 8u), arg3 = X86_MEM32(ctx.esp + 12u);
    const uint32_t arg4 = X86_MEM32(ctx.esp + 16u), arg5 = X86_MEM32(ctx.esp + 20u);
    __imp__sub_002CBB70(ctx, base);
    if (target) {
        LOGE("MODEAUDIO enqueue caller=%08X index=%u args=%08X/%08X/%08X/%08X result=%08X",
             caller, index, arg2, arg3, arg4, arg5, ctx.eax);
        LogModeAudio(base, "enqueue", ModeAudioStream(base, 4), caller);
    }
}
X86_FUNC(__imp__sub_002CB5D0);
X86_FUNC(sub_002CB5D0) {
    if (!ModeTrace()) return __imp__sub_002CB5D0(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), stream = X86_MEM32(ctx.esp + 12u);
    const uint32_t consumed = X86_MEM32(ctx.esp + 8u);
    const bool target = stream != 0 && stream == ModeAudioStream(base, 4);
    static uint32_t calls = 0;
    const bool sample = target && (++calls <= 4 || calls % 300u == 0);
    if (sample) {
        LOGE("MODEAUDIO callback caller=%08X consumed=%u calls=%u", caller, consumed, calls);
        LogModeAudio(base, "callback-before", stream, caller);
    }
    __imp__sub_002CB5D0(ctx, base);
    if (sample) LogModeAudio(base, "callback-after", stream, caller);
}
X86_FUNC(__imp__sub_002D56F0);
X86_FUNC(sub_002D56F0) {
    if (!ModeTrace()) return __imp__sub_002D56F0(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), controller = X86_MEM32(ctx.esp + 4u);
    const uint32_t stream = ModeAudioStream(base, 4);
    const uint32_t index = ModeField32(base, stream, 8u);
    const bool target = ModeReadable(stream, 0xCu) && ModeField32(base, controller, 0x20u) == index;
    static uint32_t calls = 0;
    const uint32_t before = target ? ModeField32(base, controller, 0x18u) : 0;
    const bool sample = target && (++calls <= 4 || calls % 300u == 0);
    __imp__sub_002D56F0(ctx, base);
    if (sample)
        LOGE("MODEAUDIO worker caller=%08X calls=%u ctrl=%08X buffer=%08X cursor_before=%u "
             "cursor_after=%u length=%u target=%u consumed=%u",
             caller, calls, controller, ModeField32(base, controller, 8u), before,
             ModeField32(base, controller, 0x18u), ModeField32(base, controller, 0x14u),
             ModeField32(base, controller, 0x24u), ModeField32(base, controller, 0x28u));
}
X86_FUNC(__imp__sub_000662E0);
X86_FUNC(sub_000662E0) {
    if (!ModeTrace()) return __imp__sub_000662E0(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp);
    LOGE("MODE1 662E0 enter caller=%08X", caller);
    LogMode1(base, "662E0 enter", 0);
    __imp__sub_000662E0(ctx, base);
    LogMode1(base, "662E0 leave", 0);
}
// 0x66130 and 0x150C00 are stateful polls: observe their existing calls,
// never invoke them from the diagnostic.
X86_FUNC(__imp__sub_00066130);
X86_FUNC(sub_00066130) {
    if (!ModeTrace()) return __imp__sub_00066130(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp), selected = X86_MEM8(0x44824Au);
    const uint32_t record = selected < 3 ? 0x448208u + selected * 16u : 0;
    const uint32_t item = ModeRead32(base, record);
    __imp__sub_00066130(ctx, base);
    if (caller >= 0x682B0u && caller < 0x692E0u) {
        static uint32_t calls = 0, last_result = 0xFFFFFFFFu, last_caller = 0xFFFFFFFFu;
        const uint32_t result = ctx.eax & 0xFFu;
        ++calls;
        if (calls <= 4 || result != last_result || caller != last_caller || calls % 300u == 0)
            LOGE("MODE1 66130 caller=%08X calls=%u result=%u phase=%u stage=%u selected=%u "
                 "record=%08X item=%08X item4=%08X record4=%08X record8=%08X recordC=%02X",
                 caller, calls, result, X86_MEM32(0x448238u), X86_MEM32(0x44823Cu), selected,
                 record, item, ModeRead32(base, item + 4u), ModeRead32(base, record + 4u),
                 ModeRead32(base, record + 8u), ModeRead8(base, record + 0xCu));
        last_result = result;
        last_caller = caller;
    }
}
X86_FUNC(__imp__sub_00150C00);
X86_FUNC(sub_00150C00) {
    const uint32_t caller = X86_MEM32(ctx.esp);
    const uint32_t p1_obj_before = Phase1Trace() ? X86_MEM32(0x480C8Cu) : 0;
    const uint32_t p1_state_before = Phase1Trace() ? ModeRead32(base, p1_obj_before) : 0;
    __imp__sub_00150C00(ctx, base);
    if (Phase1Trace()) {
        static uint64_t calls = 0;
        static uint32_t last_caller = 0xFFFFFFFFu, last_result = 0xFFFFFFFFu;
        static uint32_t last_obj = 0xFFFFFFFFu, last_state = 0xFFFFFFFFu;
        static uint32_t last_p20 = 0xFFFFFFFFu, last_p21 = 0xFFFFFFFFu;
        static uint32_t last_p22 = 0xFFFFFFFFu, last_p23 = 0xFFFFFFFFu, last_p24 = 0xFFFFFFFFu;
        static uint32_t last_p25 = 0xFFFFFFFFu, last_p26 = 0xFFFFFFFFu;
        const uint32_t result = ctx.eax & 0xFFu, obj = X86_MEM32(0x480C8Cu);
        const uint32_t state = ModeRead32(base, obj);
        const uint32_t p20 = ModeRead8(base, obj + 0x20u), p21 = ModeRead8(base, obj + 0x21u);
        const uint32_t p22 = ModeRead8(base, obj + 0x22u), p23 = ModeRead8(base, obj + 0x23u);
        const uint32_t p24 = ModeRead8(base, obj + 0x24u), p25 = ModeRead8(base, obj + 0x25u);
        const uint32_t p26 = ModeRead8(base, obj + 0x26u);
        ++calls;
        const bool changed = caller != last_caller || result != last_result || obj != last_obj ||
            state != last_state || p20 != last_p20 || p21 != last_p21 || p22 != last_p22 ||
            p23 != last_p23 || p24 != last_p24 || p25 != last_p25 || p26 != last_p26;
        if (calls <= 20 || changed)
            LOGE("P1 150C00 t=%llu n=%llu caller=%08X result=%02X obj=%08X state=%08X "
                 "p20=%02X p21=%02X p22=%02X p23=%02X p24=%02X p25=%02X p26=%02X",
                 (unsigned long long)Phase1Ms(), (unsigned long long)calls, caller, result,
                 obj, state, p20, p21, p22, p23, p24, p25, p26);
        last_caller = caller; last_result = result; last_obj = obj; last_state = state;
        last_p20 = p20; last_p21 = p21; last_p22 = p22; last_p23 = p23;
        last_p24 = p24; last_p25 = p25; last_p26 = p26;
        g_phase1_last_150c00 = result;
        if (state != p1_state_before || result == 0)
            g_phase1_last_func = 0x00150C00u;
    }
    if (!ModeTrace()) return;
    if (caller == 0x683CDu || caller == 0x692CDu) {
        static uint32_t calls = 0, last_result = 0xFFFFFFFFu, last_state = 0xFFFFFFFFu;
        const uint32_t result = ctx.eax & 0xFFu, obj = X86_MEM32(0x480C8Cu);
        const uint32_t state = ModeRead32(base, obj);
        ++calls;
        if (calls <= 4 || result != last_result || state != last_state || calls % 300u == 0)
            LOGE("MODE1 150C00 caller=%08X calls=%u result=%u obj=%08X state=%08X "
                 "progress=%02X/%02X/%02X/%02X/%02X",
                 caller, calls, result, obj, state, ModeRead8(base, obj + 0x20u),
                 ModeRead8(base, obj + 0x21u), ModeRead8(base, obj + 0x22u),
                 ModeRead8(base, obj + 0x23u), ModeRead8(base, obj + 0x24u));
        last_result = result;
        last_state = state;
    }
}
X86_FUNC(__imp__sub_00150960);
X86_FUNC(sub_00150960) {
    const bool trace = Phase1Trace();
    const uint32_t caller = X86_MEM32(ctx.esp);
    if (trace) {
        const uint32_t c78 = X86_MEM32(0x480C78u);
        const uint32_t side = ModeRead8(base, c78 + 0x40u);
        const uint32_t tbl = X86_MEM32(0x4808D8u);
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        g_init150960_152c40_ret = 0xFFFFFFFFu;
        g_init150960_152c40_calls = 0;
        g_init150960_242880_ret = 0xFFFFFFFFu;
        g_init150960_242880_calls = 0;
        g_init150960_fcw0 = ctx.fcw;
        LOGE("P1 INIT150960 enter t=%llu caller=%08X side=%02X tbl=%08X c6=%02X/%02X "
             "bl=%02X p22=%02X p25=%02X g42=%02X g39=%08X",
             (unsigned long long)Phase1Ms(), caller, side, tbl,
             ModeRead8(base, tbl + side + 6u), ModeRead8(base, tbl + (side ^ 1u) + 6u),
             ctx.ebx & 0xFFu, ModeRead8(base, obj + 0x22u), ModeRead8(base, obj + 0x25u),
             X86_MEM8(0x42F8A8u), X86_MEM32(0x39AC60u));
        g_init150960 = true;
    }
    __imp__sub_00150960(ctx, base);
    if (trace) {
        g_init150960 = false;
        const uint32_t c78 = X86_MEM32(0x480C78u);
        const uint32_t side = ModeRead8(base, c78 + 0x40u);
        const uint32_t tbl = X86_MEM32(0x4808D8u);
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        LOGE("P1 INIT150960 leave t=%llu caller=%08X side=%02X c6=%02X/%02X bl=%02X "
             "p22=%02X p25=%02X 152c40=%08X/%u 242880=%08X/%u fcw=%04X->%04X",
             (unsigned long long)Phase1Ms(), caller, side,
             ModeRead8(base, tbl + side + 6u), ModeRead8(base, tbl + (side ^ 1u) + 6u),
             ctx.ebx & 0xFFu, ModeRead8(base, obj + 0x22u), ModeRead8(base, obj + 0x25u),
             g_init150960_152c40_ret, g_init150960_152c40_calls,
             g_init150960_242880_ret, g_init150960_242880_calls,
             g_init150960_fcw0, g_init150960_fcw1);
    }
}
X86_FUNC(__imp__sub_00152C40);
X86_FUNC(sub_00152C40) {
    const bool trace = g_init150960 && Phase1Trace();
    const uint32_t caller = trace ? X86_MEM32(ctx.esp) : 0;
    __imp__sub_00152C40(ctx, base);
    if (trace) {
        ++g_init150960_152c40_calls;
        g_init150960_152c40_ret = ctx.eax;
        LOGE("P1 INIT152C40 t=%llu caller=%08X ret=%08X",
             (unsigned long long)Phase1Ms(), caller, ctx.eax);
    }
}
// XBE_RNG_SEED=<hex>: pins the seed of every random generator the game makes, which it otherwise takes from
// the clock (each run's weather, among the rest, differs). Generator n gets <hex> + n * 0x9E3779B9 in the order
// they are made, so they stay distinct from each other and the same from run to run. Off by default.
static std::optional<uint32_t> PinnedRngSeed(uint32_t n) {
    static const std::optional<uint32_t> base = []() -> std::optional<uint32_t> {
        const char* v = std::getenv("XBE_RNG_SEED");
        if (!v || !*v) return std::nullopt;
        return uint32_t(std::strtoul(v, nullptr, 16));
    }();
    if (!base) return std::nullopt;
    return *base + n * 0x9E3779B9u;
}
static uint32_t g_rng_made = 0;

// XBE_WEATHER=clear|rain|snow (diagnostic): the weather of a Play Now game in an open stadium, which the title
// otherwise draws at random. sub_000773B0 is the draw: into the new game's weather (edi) it puts the precipitation
// (+0x24, 0 to 1), how it comes and goes (+0x30, 0 steady) and the temperature (+0x45, F). The draw still runs, so
// the random numbers after it are the same; then these three are replaced, with the values the title gives a stadium
// of fixed weather: 0 at 78 F, 0.75 at 78 F, 0.75 at 10 F (it snows at 32 F or less). Off by default.
X86_FUNC(__imp__sub_000773B0);
X86_FUNC(sub_000773B0) {
    struct Weather {
        float precipitation;
        uint8_t temperature;
    };
    static const std::optional<Weather> weather = []() -> std::optional<Weather> {
        const char* v = std::getenv("XBE_WEATHER");  // XBE_WEATHER=clear|rain|snow: the weather of a Play Now game in an open stadium
        const std::string_view w = v ? v : "";
        if (w == "clear") return Weather{0.0f, 78};
        if (w == "rain") return Weather{0.75f, 78};
        if (w == "snow") return Weather{0.75f, 10};
        if (!w.empty()) LOGW("XBE_WEATHER=%s: not clear, rain or snow; ignored", v);
        return std::nullopt;
    }();
    const uint32_t record = ctx.edi;
    __imp__sub_000773B0(ctx, base);
    if (!weather) return;
    LOGI("XBE_WEATHER: precipitation %.2f -> %.2f, temperature %u F -> %u F", X86_MEMF32(record + 0x24u),
         weather->precipitation, X86_MEM8(record + 0x45u), weather->temperature);
    X86_MEMF32(record + 0x24u) = weather->precipitation;
    X86_MEM32(record + 0x30u) = 0u;
    X86_MEM8(record + 0x45u) = weather->temperature;
}

X86_FUNC(__imp__sub_00242410);
X86_FUNC(sub_00242410) {
    const uint32_t caller = X86_MEM32(ctx.esp);
    // sub_002427F0 makes its generators through here (return address 0x242801) and has pinned the seed already
    if (caller != 0x00242801u)
        if (auto pin = PinnedRngSeed(g_rng_made)) {
            ++g_rng_made;
            X86_MEM32(ctx.esp + 4u) = *pin;
        }
    const uint32_t seed = X86_MEM32(ctx.esp + 4u);
    __imp__sub_00242410(ctx, base);
    if (Phase1Trace())
        LOGE("RNG NEW410 t=%llu caller=%08X seed=%08X obj=%08X",
             (unsigned long long)Phase1Ms(), caller, seed, ctx.eax);
}
X86_FUNC(__imp__sub_002427F0);
X86_FUNC(sub_002427F0) {
    const uint32_t caller = X86_MEM32(ctx.esp);
    const uint32_t index = X86_MEM32(ctx.esp + 4u);
    if (auto pin = PinnedRngSeed(g_rng_made)) {
        ++g_rng_made;
        X86_MEM32(ctx.esp + 8u) = *pin;
    }
    const uint32_t seed = X86_MEM32(ctx.esp + 8u);
    __imp__sub_002427F0(ctx, base);
    if (Phase1Trace())
        LOGE("RNG NEW27F0 t=%llu caller=%08X index=%u seed=%08X obj=%08X",
             (unsigned long long)Phase1Ms(), caller, index, seed, ctx.eax);
}
X86_FUNC(__imp__sub_00242880);
X86_FUNC(sub_00242880) {
    const bool trace = g_init150960 && Phase1Trace();
    const uint32_t a1 = trace ? X86_MEM32(ctx.esp + 4u) : 0;
    const uint32_t a2 = trace ? X86_MEM32(ctx.esp + 8u) : 0;
    const uint16_t fcw0 = trace ? ctx.fcw : 0;
    const double st0 = trace ? X87_ST(0) : 0.0;
    __imp__sub_00242880(ctx, base);
    if (trace) {
        ++g_init150960_242880_calls;
        g_init150960_242880_ret = ctx.eax;
        g_init150960_fcw1 = ctx.fcw;
        const uint32_t rngIndex = ModeReadable(a1, 8u) ? X86_MEM32(a1) : 0xDEADBEEFu;
        const uint32_t rngState = ModeReadable(a1, 8u) ? X86_MEM32(a1 + 4u) : 0xDEADBEEFu;
        LOGE("P1 INIT242880 t=%llu caller=%08X arg1=%08X arg2=%08X st0=%g "
             "rng=%u/%08X fcw=%04X->%04X ret=%08X al=%02X",
             (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), a1, a2, st0,
             rngIndex, rngState, fcw0, ctx.fcw, ctx.eax, ctx.eax & 0xFFu);
    }
}
X86_FUNC(__imp__sub_0022CDF8);
X86_FUNC(sub_0022CDF8) {
    const bool trace = g_init150960 && Phase1Trace();
    const double in = trace ? X87_ST(0) : 0.0;
    const uint16_t fcw0 = trace ? ctx.fcw : 0;
    __imp__sub_0022CDF8(ctx, base);
    if (trace)
        LOGE("P1 INIT22CDF8 t=%llu in=%.9g fcw=%04X->%04X ret=%08X",
             (unsigned long long)Phase1Ms(), in, fcw0, ctx.fcw, ctx.eax);
}
X86_FUNC(__imp__sub_000637E0);
X86_FUNC(sub_000637E0) {
    uint32_t before = 0, caller = 0;
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        before = ModeRead8(base, obj + 0x22u);
        caller = X86_MEM32(ctx.esp);
    }
    __imp__sub_000637E0(ctx, base);
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        const uint32_t after = ModeRead8(base, obj + 0x22u);
        LOGE("P1 HOOK637E0 t=%llu caller=%08X obj=%08X p22=%02X->%02X",
             (unsigned long long)Phase1Ms(), caller, obj, before, after);
        if (after != before) Phase1Note(0x000637E0u);
    }
}
X86_FUNC(__imp__sub_00150370);
X86_FUNC(sub_00150370) {
    uint32_t before = 0, caller = 0;
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        before = ModeRead8(base, obj + 0x22u);
        caller = X86_MEM32(ctx.esp);
    }
    __imp__sub_00150370(ctx, base);
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        const uint32_t after = ModeRead8(base, obj + 0x22u);
        LOGE("P1 HOOK150370 t=%llu caller=%08X obj=%08X p22=%02X->%02X ret=%02X",
             (unsigned long long)Phase1Ms(), caller, obj, before, after, ctx.eax & 0xFFu);
        if (after != before) Phase1Note(0x00150370u);
    }
}
X86_FUNC(__imp__sub_001512D0);
X86_FUNC(sub_001512D0) {
    uint32_t before = 0, caller = 0;
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        before = ModeRead8(base, obj + 0x22u);
        caller = X86_MEM32(ctx.esp);
    }
    __imp__sub_001512D0(ctx, base);
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        const uint32_t after = ModeRead8(base, obj + 0x22u);
        LOGE("P1 HOOK1512D0 t=%llu caller=%08X obj=%08X p22=%02X->%02X",
             (unsigned long long)Phase1Ms(), caller, obj, before, after);
        if (after != before) Phase1Note(0x001512D0u);
    }
}
X86_FUNC(__imp__sub_00151AE0);
X86_FUNC(sub_00151AE0) {
    if (Phase1Trace()) {
        const uint32_t c90 = X86_MEM32(0x480C90u);
        LOGE("P1 CALL151AE0 t=%llu caller=%08X c90=%08X state2c=%08X",
             (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), c90, ModeRead32(base, c90 + 0x2Cu));
        Phase1Note(0x00151AE0u);
    }
    __imp__sub_00151AE0(ctx, base);
}
X86_FUNC(__imp__sub_00163B40);
X86_FUNC(sub_00163B40) {
    uint32_t before[5] = {};
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        for (uint32_t i = 0; i < 5; ++i) before[i] = ModeRead8(base, obj + 0x20u + i);
    }
    __imp__sub_00163B40(ctx, base);
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        uint32_t after[5] = {};
        bool changed = false;
        for (uint32_t i = 0; i < 5; ++i) {
            after[i] = ModeRead8(base, obj + 0x20u + i);
            changed = changed || after[i] != before[i];
        }
        if (changed) {
            Phase1Note(0x00163B40u);
            LOGE("P1 WRITE163B40 t=%llu caller=%08X event=%08X arg=%08X "
                 "p20=%02X p21=%02X p22=%02X p23=%02X p24=%02X",
                 (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), ctx.eax, ctx.ecx,
                 after[0], after[1], after[2], after[3], after[4]);
        }
    }
}
X86_FUNC(__imp__sub_00163BE0);
X86_FUNC(sub_00163BE0) {
    uint32_t before[5] = {};
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        for (uint32_t i = 0; i < 5; ++i) before[i] = ModeRead8(base, obj + 0x20u + i);
    }
    __imp__sub_00163BE0(ctx, base);
    if (Phase1Trace()) {
        const uint32_t obj = X86_MEM32(0x480C8Cu);
        uint32_t after[5] = {};
        bool changed = false;
        for (uint32_t i = 0; i < 5; ++i) {
            after[i] = ModeRead8(base, obj + 0x20u + i);
            changed = changed || after[i] != before[i];
        }
        if (changed) {
            Phase1Note(0x00163BE0u);
            LOGE("P1 WRITE163BE0 t=%llu caller=%08X event=%08X arg=%08X "
                 "p20=%02X p21=%02X p22=%02X p23=%02X p24=%02X",
                 (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), ctx.eax, ctx.ecx,
                 after[0], after[1], after[2], after[3], after[4]);
        }
    }
}
// Player action 0x90990(p1, control, value): control 0x5C starts the play
// (0x13B6D0) when the controller/side gates hold. XBE_TRACE_PLAYCTL=1 logs each
// distinct control id once with the gate bytes. Log-only.
X86_FUNC(__imp__sub_00090990);
X86_FUNC(sub_00090990) {
    static const bool trace = std::getenv("XBE_TRACE_PLAYCTL") != nullptr;
    if (trace) {
        const uint32_t p1 = X86_MEM32(ctx.esp + 4);
        const uint32_t ctl = X86_MEM32(ctx.esp + 8) & 0xFFu;
        static uint8_t seen[256] = {};
        if (!seen[ctl]) {
            seen[ctl] = 1;
            const uint32_t tbl = X86_MEM32(0x4808D8u);
            const uint32_t c78p = X86_MEM32(0x480C78u);
            const uint32_t side = c78p ? ModeRead8(base, c78p + 0x40u) : 0xFFu;
            const uint32_t s6 = tbl ? ModeRead8(base, tbl + 6u) : 0xFFFFFFFFu;
            const uint32_t s7 = tbl ? ModeRead8(base, tbl + 7u) : 0xFFFFFFFFu;
            const uint32_t tbl2 = tbl ? ModeRead32(base, tbl) : 0;
            const uint32_t pc = tbl2 ? ModeRead8(base, tbl2 + p1 * 4u) : 0xFFFFFFFFu;
            const uint32_t f0 = ModeRead32(base, 0x4808F0u);
            const uint32_t ready = f0 ? ModeRead8(base, f0 + 0x151u) : 0xFFFFFFFFu;
            LOGE("PLAYCTL first ctl=%u p1=%u side=%02X s6=%02X s7=%02X pctl=%02X ready=%02X",
                 ctl, p1, side, s6, s7, pc, ready);
        }
    }
    __imp__sub_00090990(ctx, base);
}
// Pre-snap state machine 0x152110: state [0x480C90+0x2C], play clock at
// +0x18/+0x1C, flag +0x31. XBE_TRACE_SNAP=1 logs state changes. Log-only.
X86_FUNC(__imp__sub_00152110);
X86_FUNC(sub_00152110) {
    if (Phase1Trace()) {
        const uint32_t c90 = X86_MEM32(0x480C90u);
        LOGE("P1 CALL152110 t=%llu caller=%08X c90=%08X state2c=%08X",
             (unsigned long long)Phase1Ms(), X86_MEM32(ctx.esp), c90,
             ModeRead32(base, c90 + 0x2Cu));
    }
    static const bool trace = std::getenv("XBE_TRACE_SNAP") != nullptr;
    if (trace) {
        const uint32_t c90 = ModeRead32(base, 0x480C90u);
        const uint32_t st = c90 ? ModeRead32(base, c90 + 0x2Cu) : 0;
        const uint32_t c18 = c90 ? ModeRead32(base, c90 + 0x18u) : 0;
        const uint32_t c1c = c90 ? ModeRead32(base, c90 + 0x1Cu) : 0;
        const uint32_t f31 = c90 ? ModeRead8(base, c90 + 0x31u) : 0;
        static uint32_t last = 0xFFFFFFFFu, n = 0;
        if (st != last || (++n % 600u == 0)) {
            last = st;
            LOGE("SNAP state=%d clock=%d/%d flag31=%02X", int(st), int(c18), int(c1c), f31);
        }
    }
    __imp__sub_00152110(ctx, base);
}
// The game's pad read 0x248E40 (its only XInputGetState call, once a frame per port). XBE_TRACE_BALLSNAP=1 logs when
// the ball (Play Now, 0x81C60150: x, y, height in yards) comes to rest and when it first moves again, so the snap
// can be timed against the A presses XInputGetState logs. Log-only.
X86_FUNC(__imp__sub_00248E40);
X86_FUNC(sub_00248E40) {
    __imp__sub_00248E40(ctx, base);
    static const bool trace = std::getenv("XBE_TRACE_BALLSNAP") != nullptr;
    if (!trace) return;
    const uint32_t xi = ModeRead32(base, 0x81C60150u), yi = ModeRead32(base, 0x81C60154u);
    static uint32_t lx = 0, ly = 0;
    static int still = 0;
    const bool moved = xi != lx || yi != ly;
    float x = 0, y = 0;
    std::memcpy(&x, &xi, 4);
    std::memcpy(&y, &yi, 4);
    if (moved && still >= 120) LOGE("BALLSNAP moved after %d still reads, at %.2f, %.2f", still, x, y);
    still = moved ? 0 : still + 1;
    if (still == 120) LOGE("BALLSNAP still at %.2f, %.2f", x, y);
    lx = xi;
    ly = yi;
}
// UIStudio per-screen handler 0x16D080 (screen 14 on the play-call path).
// Its return decides whether the action switch (e.g. action 0xE -> 0x37410)
// runs. XBE_TRACE_DISPATCH=1 logs args/return samples. Log-only.
X86_FUNC(__imp__sub_0016D080);
X86_FUNC(sub_0016D080) {
    static const bool trace = std::getenv("XBE_TRACE_DISPATCH") != nullptr;
    if (!trace) { __imp__sub_0016D080(ctx, base); return; }
    const uint32_t a1 = X86_MEM32(ctx.esp + 4), a2 = X86_MEM32(ctx.esp + 8);
    const uint32_t a3 = X86_MEM32(ctx.esp + 0xC), a4 = X86_MEM32(ctx.esp + 0x10);
    __imp__sub_0016D080(ctx, base);
    static uint32_t n = 0, nz = 0;
    const uint32_t ret = ctx.eax & 0xFFu;
    ++n; if (ret) ++nz;
    if (n <= 8 || n % 500u == 0)
        LOGE("DISP 16D080 a=%08X/%08X/%08X/%08X ret=%u n=%u nz=%u", a1, a2, a3, a4, ret, n, nz);
}
// Play-readiness chain: 0x13B960 gates control 0x5C -> 0x13B6D0.
// XBE_TRACE_READY=1 logs its inputs/return and the three component returns.
X86_FUNC(__imp__sub_0013AFC0);
X86_FUNC(sub_0013AFC0) {
    static const bool trace = std::getenv("XBE_TRACE_READY") != nullptr;
    if (!trace) { __imp__sub_0013AFC0(ctx, base); return; }
    __imp__sub_0013AFC0(ctx, base);
    static uint32_t n=0; ++n;
    if (n<=12 || n%200u==0) LOGE("READY 13AFC0 ret=%u n=%u", ctx.eax & 0xFFu, n);
}
X86_FUNC(__imp__sub_00063380);
X86_FUNC(sub_00063380) {
    static const bool trace = std::getenv("XBE_TRACE_READY") != nullptr;
    if (!trace) { __imp__sub_00063380(ctx, base); return; }
    __imp__sub_00063380(ctx, base);
    static uint32_t n=0; ++n;
    if (n<=12 || n%200u==0) LOGE("READY 63380 ret=%u n=%u", ctx.eax & 0xFFu, n);
}
X86_FUNC(__imp__sub_0013BA10);
X86_FUNC(sub_0013BA10) {
    static const bool trace = std::getenv("XBE_TRACE_READY") != nullptr;
    if (!trace) { __imp__sub_0013BA10(ctx, base); return; }
    static uint32_t n=0; ++n;
    if (n<=12 || n%200u==0) {
        const uint32_t c78 = X86_MEM32(0x480C78u);
        const uint32_t b40 = X86_MEM8(c78 + 0x40u);
        const uint32_t p8ac = X86_MEM32(0x4808ACu);
        const uint32_t w8 = X86_MEM16(p8ac + 8u);
        const uint32_t arr = X86_MEM32(p8ac);
        const uint32_t base_rec = arr + w8 * b40 * 0x1520u + 0xB9Fu;
        LOGE("READY 13BA10 in c78=%08X b40=%02X b94=%08X 8AC=%08X w8=%04X base=%08X",
             c78, b40, X86_MEM32(0x480B94u), p8ac, w8, base_rec);
        static uint32_t dumped_b40 = 0xFFFFu;
        if (n <= 3 || b40 != dumped_b40) {
            dumped_b40 = b40;
            for (uint32_t i = 0; i < 11; ++i) {
                const uint32_t r = base_rec + i * 0x1520u;
                LOGE("READY REC b40=%u i=%u d8=%08X b0=%02X d8a3=%08X f=%08X", b40, i,
                     X86_MEM32(r - 0xB93u), X86_MEM8(r), X86_MEM32(r - 0x8A3u),
                     X86_MEM32(r - 0x9EBu));
            }
        }
    }
    __imp__sub_0013BA10(ctx, base);
    if (n<=12 || n%200u==0) LOGE("READY 13BA10 ret=%u n=%u", ctx.eax & 0xFFu, n);
}
static uint32_t B40Read(uint8_t* base) {
    const uint32_t p = X86_MEM32(0x480C78u);
    return (p >= 0x80000000u && p < 0x84000000u) ? X86_MEM8(p + 0x40u) : 0xFFu;
}
X86_FUNC(__imp__sub_002B3700);
X86_FUNC(sub_002B3700) {
    static const bool trace = std::getenv("XBE_TRACE_B40") != nullptr;
    if (!trace) { __imp__sub_002B3700(ctx, base); return; }
    const uint32_t before = B40Read(base);
    __imp__sub_002B3700(ctx, base);
    const uint32_t after = B40Read(base);
    if (before != after) LOGE("B40WRITE 2B3700 c78=%08X %02X->%02X", X86_MEM32(0x480C78u), before, after);
}
X86_FUNC(__imp__sub_002AF200);
X86_FUNC(sub_002AF200) {
    static const bool trace = std::getenv("XBE_TRACE_B40") != nullptr;
    if (!trace) { __imp__sub_002AF200(ctx, base); return; }
    const uint32_t before = B40Read(base);
    __imp__sub_002AF200(ctx, base);
    const uint32_t after = B40Read(base);
    if (before != after) LOGE("B40WRITE 2AF200 c78=%08X %02X->%02X", X86_MEM32(0x480C78u), before, after);
}
X86_FUNC(__imp__sub_00091D00);
X86_FUNC(sub_00091D00) {
    static const bool trace = std::getenv("XBE_TRACE_CPUSTART") != nullptr;
    if (!trace) { __imp__sub_00091D00(ctx, base); return; }
    const uint32_t c78 = X86_MEM32(0x480C78u);
    const uint32_t b40 = c78 ? X86_MEM8(c78 + 0x40u) : 0xFFu;
    const uint32_t d8 = X86_MEM32(0x4808D8u);
    const uint32_t slot = d8 ? X86_MEM8(d8 + b40 + 6u) : 0xFFu;
    const uint32_t f0 = X86_MEM32(0x4808F0u);
    const uint32_t f151 = f0 ? X86_MEM8(f0 + 0x151u) : 0xFFu;
    static uint32_t last = 0xFFFFFFFFu;
    const uint32_t tuple = (b40 << 24) | (slot << 16) | (f151 << 8);
    if (tuple != last) {
        last = tuple;
        LOGE("CPUSTART b40=%02X d8=%08X slot=%02X f151=%02X c78=%08X", b40, d8, slot, f151, c78);
    }
    __imp__sub_00091D00(ctx, base);
}
X86_FUNC(__imp__sub_001217D0);
X86_FUNC(sub_001217D0) {
    static const bool trace = std::getenv("XBE_TRACE_B40") != nullptr;
    if (!trace) { __imp__sub_001217D0(ctx, base); return; }
    const uint32_t arg = X86_MEM32(ctx.esp + 4);
    const uint32_t before = (arg >= 0x80000000u && arg < 0x84000000u) ? X86_MEM8(arg + 0x40u) : 0xFFu;
    __imp__sub_001217D0(ctx, base);
    LOGE("B40 1217D0 arg=%08X b94=%08X c78=%08X f40=%u->%u", arg,
         X86_MEM32(0x480B94u), X86_MEM32(0x480C78u), before,
         (arg >= 0x80000000u && arg < 0x84000000u) ? X86_MEM8(arg + 0x40u) : 0xFFu);
}
X86_FUNC(__imp__sub_00121A90);
X86_FUNC(sub_00121A90) {
    static const bool trace = std::getenv("XBE_TRACE_B40") != nullptr;
    if (!trace) { __imp__sub_00121A90(ctx, base); return; }
    const uint32_t b94 = X86_MEM32(0x480B94u);
    const uint32_t before = (b94 >= 0x80000000u && b94 < 0x84000000u) ? X86_MEM8(b94 + 0x40u) : 0xFFu;
    __imp__sub_00121A90(ctx, base);
    LOGE("B40 121A90 b94=%08X c78=%08X f40=%u->%u", b94, X86_MEM32(0x480C78u), before,
         (b94 >= 0x80000000u && b94 < 0x84000000u) ? X86_MEM8(b94 + 0x40u) : 0xFFu);
}
X86_FUNC(__imp__sub_0013B960);
X86_FUNC(sub_0013B960) {
    static const bool trace = std::getenv("XBE_TRACE_READY") != nullptr;
    if (!trace) { __imp__sub_0013B960(ctx, base); return; }
    const uint32_t c78r = X86_MEM32(0x480C78u);
    const uint32_t side = c78r ? X86_MEM8(c78r + 0x40u) : 0xFFu;
    const uint32_t f0r = X86_MEM32(0x4808F0u);
    const uint32_t c142 = f0r ? X86_MEM16(f0r + 0x142u) : 0xFFFFu;
    const uint32_t c4cr = X86_MEM32(0x48084Cu);
    const uint32_t c4c = c4cr ? X86_MEM32(c4cr + 0xCu) : 0xFFFFFFFFu;
    const uint32_t f8d = c78r ? X86_MEM8(c78r + 0x8Du) : 0xFFu;
    __imp__sub_0013B960(ctx, base);
    static uint32_t n=0; ++n;
    if (n<=16 || n%200u==0)
        LOGE("READY 13B960 side=%02X c142=%u c4c=%u f8d=%02X ret=%u n=%u", side, c142, c4c, f8d, ctx.eax & 0xFFu, n);
}
// Observe the screen-0x25 handler which can update the phase-1 poll's byte.
// Event 3 is a frequent background update; the other events are useful here.
X86_FUNC(__imp__sub_00163C90);
X86_FUNC(sub_00163C90) {
    if (!ModeTrace() && !Phase1Trace()) return __imp__sub_00163C90(ctx, base);
    const uint32_t event = ctx.eax, arg = ctx.ecx, caller = X86_MEM32(ctx.esp);
    const uint32_t obj = X86_MEM32(0x480C8Cu);
    uint32_t before[5] = {};
    for (uint32_t i = 0; i < 5; ++i) before[i] = ModeRead8(base, obj + 0x20u + i);
    __imp__sub_00163C90(ctx, base);
    if (Phase1Trace()) {
        uint32_t after[5] = {};
        bool changed = false;
        const uint32_t obj2 = X86_MEM32(0x480C8Cu);
        for (uint32_t i = 0; i < 5; ++i) {
            after[i] = ModeRead8(base, obj2 + 0x20u + i);
            changed = changed || after[i] != before[i];
        }
        if (changed) {
            Phase1Note(0x00163C90u);
            LOGE("P1 WRITE163C90 t=%llu caller=%08X event=%08X arg=%08X "
                 "p20=%02X p21=%02X p22=%02X p23=%02X p24=%02X",
                 (unsigned long long)Phase1Ms(), caller, event, arg,
                 after[0], after[1], after[2], after[3], after[4]);
        }
    }
    if (!ModeTrace()) return;
    if (event >= 0x80000000u && event <= 0x80000002u) {
        LOGE("MODE1 screen25 event=%08X caller=%08X arg=%08X arg32=%08X "
             "obj=%08X value20=%02X->%02X result=%02X",
             event, caller, arg, ModeRead32(base, arg), obj, before[0],
             ModeReadable(obj, 0x21u) ? X86_MEM8(obj + 0x20u) : 0xFFFFFFFFu, ctx.eax & 0xFFu);
        if (event == 0x80000000u) {
            const uint32_t tbl = X86_MEM32(0x4808D8u);
            LOGE("MODE1 slots side=%02X s6=%02X s7=%02X p0=%02X p1=%02X f151=%02X",
                 X86_MEM8(0x480C78u + 0x40u),
                 tbl ? ModeRead8(base, tbl + 6u) : 0xFFu,
                 tbl ? ModeRead8(base, tbl + 7u) : 0xFFu,
                 tbl ? ModeRead8(base, tbl) : 0xFFu,
                 tbl ? ModeRead8(base, tbl + 4u) : 0xFFu,
                 ModeRead8(base, 0x4808F0u + 0x151u));
        }
    }
}
X86_FUNC(__imp__sub_00038D80);
X86_FUNC(sub_00038D80) {
    if (!ModeTrace()) return __imp__sub_00038D80(ctx, base);
    const uint32_t caller = X86_MEM32(ctx.esp);
    LogMode(base, "38D80 enter", caller, 0xFFFFFFFFu, 0xFFFFFFFFu);
    __imp__sub_00038D80(ctx, base);
    LogMode(base, "38D80 leave", caller, 0xFFFFFFFFu, 0xFFFFFFFFu);
}

static void LogState(uint8_t* base, const char* tag, const char* where, uint32_t eng, uint32_t caller, uint32_t ecx = 0) {
    if (!StateTrace() || g_state_trace_budget == 0) return;
    g_state_trace_budget--;
    LOGE("STATE %s %s eng=%08X caller=%08X state=%08X flags=%08X d724=%08X ecx=%08X",
         tag, where, eng, caller, eng ? X86_MEM32(eng + 0x18F0u) : 0xFFFFFFFFu,
         eng ? X86_MEM32(eng + 0x18F4u) : 0xFFFFFFFFu, X86_MEM32(0x480724u), ecx);
}
X86_FUNC(sub_0004D090) {
    uint32_t e = ctx.edx;
    if (StateTrace()) g_state_4d090_calls++;
    LogState(base, "4D090", "enter", e, X86_MEM32(ctx.esp), X86_MEM32(ctx.esp + 4));
    __imp__sub_0004D090(ctx, base);
    LogState(base, "4D090", "leave", e, X86_MEM32(ctx.esp), 0);
}
X86_FUNC(sub_0004D0D0) {
    uint32_t e = ctx.esi;
    LogState(base, "4D0D0", "enter", e, X86_MEM32(ctx.esp));
    __imp__sub_0004D0D0(ctx, base);
    LogState(base, "4D0D0", "leave", e, X86_MEM32(ctx.esp));
}
X86_FUNC(sub_0004D130) {
    uint32_t e = ctx.eax;
    LogState(base, "4D130", "enter", e, X86_MEM32(ctx.esp));
    __imp__sub_0004D130(ctx, base);
    LogState(base, "4D130", "leave", e, X86_MEM32(ctx.esp));
}
X86_FUNC(sub_0004D190) {
    uint32_t e = ctx.eax;
    if (StateTrace()) g_state_4d190_calls++;
    LogState(base, "4D190", "enter", e, X86_MEM32(ctx.esp));
    __imp__sub_0004D190(ctx, base);
    LogState(base, "4D190", "leave", e, X86_MEM32(ctx.esp));
}
X86_FUNC(sub_0004DA20) {
    uint32_t e = ctx.esi;
    if (StartGameTrace()) LOGE("STARTGAME 4DA20 enter h18FC=%08X pos=%d/%d",
                               e ? X86_MEM32(e + 0x18FCu) : 0u,
                               e ? int32_t(X86_MEM32(e + 0x18D0u)) : 0, e ? int32_t(X86_MEM32(e + 0x18DCu)) : 0);
    LogState(base, "4DA20", "enter", e, X86_MEM32(ctx.esp));
    __imp__sub_0004DA20(ctx, base);
    LogState(base, "4DA20", "leave", e, X86_MEM32(ctx.esp));
}
X86_FUNC(sub_0004DC80) {
    uint32_t e = ctx.eax, c = ctx.ecx;
    LogState(base, "4DC80", "enter", e, X86_MEM32(ctx.esp), c);
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4DC80 bit=%u eng=%08X caller=%08X flags=%08X", c & 31u, e,
             X86_MEM32(ctx.esp), e ? X86_MEM32(e + 0x18F4u) : 0u);
    __imp__sub_0004DC80(ctx, base);
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4DC80 bit=%u after flags=%08X", c & 31u,
             e ? X86_MEM32(e + 0x18F4u) : 0u);
    LogState(base, "4DC80", "leave", e, X86_MEM32(ctx.esp), c);
}
X86_FUNC(sub_0004DCB0) {
    uint32_t e = ctx.eax, c = ctx.ecx;
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4DCB0 bit=%u eng=%08X caller=%08X flags=%08X", c & 31u, e,
             X86_MEM32(ctx.esp), e ? X86_MEM32(e + 0x18F4u) : 0u);
    __imp__sub_0004DCB0(ctx, base);
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4DCB0 bit=%u after flags=%08X", c & 31u,
             e ? X86_MEM32(e + 0x18F4u) : 0u);
}
X86_FUNC(sub_00085440) {
    uint32_t e = X86_MEM32(0x48077Cu);
    if (StartGameTrace()) LOGE("STARTGAME 85440 enter a8_3a=%02X", X86_MEM8(0x4808A8u + 0x3Au));
    LogState(base, "85440", "enter", e, X86_MEM32(ctx.esp), ctx.ecx);
    __imp__sub_00085440(ctx, base);
    LogState(base, "85440", "leave", e, X86_MEM32(ctx.esp), ctx.ecx);
}
X86_FUNC(sub_0004E0A0) {
    uint32_t e = ctx.eax;
    LogState(base, "4E0A0", "enter", e, X86_MEM32(ctx.esp));
    if (StartGameTrace()) {
        static uint32_t last_st = 0xFFFFFFFFu, last_fl = 0;
        const uint32_t st = e ? X86_MEM32(e + 0x18F0u) : 0xFFFFFFFFu;
        const uint32_t fl = e ? X86_MEM32(e + 0x18F4u) : 0xFFFFFFFFu;
        if (st != last_st || fl != last_fl) {
            last_st = st; last_fl = fl;
            LOGE("STARTGAME 4E0A0 state=%u flags=%08X h18FC=%08X pos=%d/%d caller=%08X",
                 st, fl, e ? X86_MEM32(e + 0x18FCu) : 0u,
                 e ? int32_t(X86_MEM32(e + 0x18D0u)) : 0, e ? int32_t(X86_MEM32(e + 0x18DCu)) : 0,
                 X86_MEM32(ctx.esp));
        }
    }
    __imp__sub_0004E0A0(ctx, base);
    LogState(base, "4E0A0", "leave", e, X86_MEM32(ctx.esp));
}
X86_FUNC(sub_001CB280) {
    static const bool trace = std::getenv("XBE_TRACE_FLAG") != nullptr;
    const uint32_t idx = ctx.edx;
    const uint32_t caller = X86_MEM32(ctx.esp);
    const uint32_t tbl1 = idx < 0x1000u ? X86_MEM32(0x3BE0A8u + idx * 4u) : 0;
    const uint32_t tbl2 = idx < 0x1000u ? X86_MEM32(0x3BE300u + idx * 4u) : 0;
    __imp__sub_001CB280(ctx, base);
    if (trace && idx == 0x55u)
        LOGE("FLAG 1CB280 idx=%u tbl1=%08X tbl2=%08X ret=%08X caller=%08X", idx, tbl1, tbl2, ctx.eax, caller);
}
X86_FUNC(sub_001F5C90) {
    uint32_t e = X86_MEM32(0x48077Cu);
    LogState(base, "1F5C90", "enter", e, X86_MEM32(ctx.esp));
    __imp__sub_001F5C90(ctx, base);
    LogState(base, "1F5C90", "leave", e, X86_MEM32(ctx.esp));
}

// GameLoopEnterStart 0x38560 creates the Play Now engine at 0x4DB60 and installs 0x38C00.
// Log both under XBE_TRACE_ENGINE to see whether the step actually constructed the engine.
X86_FUNC(__imp__sub_00038560);
X86_FUNC(sub_00038560) {
    static const bool trace = std::getenv("XBE_TRACE_ENGINE") != nullptr;
    // XBE_TIME_SCALE_STAGE2: switch the virtual clock at the first engine entry,
    // keeping the timing-sensitive front-end at the boot scale.
    static const double stage2 = [] {
        const char* v = std::getenv("XBE_TIME_SCALE_STAGE2");
        double d = v ? std::atof(v) : 0.0;
        return d > 0.0 ? d : 0.0;
    }();
    static bool switched = false;
    if (stage2 > 0.0 && !switched) {
        switched = true;
        kernel::SetTimeScale(stage2);
        LOGE("time-scale: engine entry, switched to %.2fx", stage2);
    }
    if (trace) LOGE("ENGINE 38560 ENTER caller=%08X eng_before=%08X", X86_MEM32(ctx.esp), X86_MEM32(0x48077Cu));
    __imp__sub_00038560(ctx, base);
    if (trace) LOGE("ENGINE 38560 LEAVE eng_after=%08X", X86_MEM32(0x48077Cu));
    if (StateTrace()) {
        uint32_t e = X86_MEM32(0x48077Cu);
        LOGE("STATE 38560 LEAVE eng=%08X state=%08X flags=%08X d724=%08X calls4D090=%u calls4D190=%u",
             e, e ? X86_MEM32(e + 0x18F0u) : 0xFFFFFFFFu,
             e ? X86_MEM32(e + 0x18F4u) : 0xFFFFFFFFu, X86_MEM32(0x480724u),
             g_state_4d090_calls, g_state_4d190_calls);
    }
}
X86_FUNC(__imp__sub_0004DB60);
X86_FUNC(sub_0004DB60) {
    static const bool trace = std::getenv("XBE_TRACE_ENGINE") != nullptr;
    if (trace) LOGE("ENGINE 4DB60 ENTER caller=%08X", X86_MEM32(ctx.esp));
    __imp__sub_0004DB60(ctx, base);
    if (trace) LOGE("ENGINE 4DB60 LEAVE eax=%08X state=%u flags=%08X", ctx.eax,
                 ctx.eax ? X86_MEM32(ctx.eax + 0x18F0) : 0xFFFFFFFFu,
                 ctx.eax ? X86_MEM32(ctx.eax + 0x18F4) : 0xFFFFFFFFu);
}
X86_FUNC(__imp__sub_0008B9A0);
X86_FUNC(sub_0008B9A0) {
    const uint32_t tbl = X86_MEM32(0x4808D8u);
    const uint32_t c6Before[2] = {X86_MEM8(tbl + 6u), X86_MEM8(tbl + 7u)};
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_0008B9A0(ctx, base);
    LogCtrlAssign("CTRL8B9A0", c6Before, caller, base);
}
X86_FUNC(__imp__sub_0008C6E0);
X86_FUNC(sub_0008C6E0) {
    const uint32_t tbl = X86_MEM32(0x4808D8u);
    const uint32_t c6Before[2] = {X86_MEM8(tbl + 6u), X86_MEM8(tbl + 7u)};
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_0008C6E0(ctx, base);
    LogCtrlAssign("CTRL8C6E0", c6Before, caller, base);
}
X86_FUNC(__imp__sub_0003A2A0);
X86_FUNC(sub_0003A2A0) {
    const uint32_t before = X86_MEM32(0x481614u);
    const uint32_t caller = X86_MEM32(ctx.esp);
    __imp__sub_0003A2A0(ctx, base);
    LogGateWrite("0x3A2A0/3A2DD", before, X86_MEM32(0x481614u), caller, base);
}
X86_FUNC(__imp__sub_00038C00);
X86_FUNC(sub_00038C00) {
    static const bool trace = std::getenv("XBE_TRACE_QUEUE") != nullptr;
    static const bool engine_trace = std::getenv("XBE_TRACE_ENGINE") != nullptr;
    if (ModeTrace()) {
        static uint32_t frames = 0, last_mode = 0xFFFFFFFFu, last_state = 0xFFFFFFFFu, last_flags = 0xFFFFFFFFu;
        const uint32_t mgr = X86_MEM32(0x480860u), mode = ModeRead32(base, mgr);
        const uint32_t eng = X86_MEM32(0x48077Cu), state = ModeRead32(base, eng + 0x18F0u);
        const uint32_t flags = ModeRead32(base, eng + 0x18F4u);
        ++frames;
        if (frames <= 4 || mode != last_mode || state != last_state || flags != last_flags || frames % 300u == 0) {
            const uint32_t clock = X86_MEM32(0x48246Cu);
            const uint32_t inner = ModeRead32(base, clock + 0xCu);
            LOGE("MODE 38C00 frame=%u clock=%08X gate=%08X outer4=%08X outer8=%08X inner=%08X "
                 "inner0=%08X inner4=%08X inner8=%08X innerC=%08X",
                 frames, clock, X86_MEM32(0x481614u),
                 ModeRead32(base, clock + 4u), ModeRead32(base, clock + 8u), inner,
                 ModeRead32(base, inner), ModeRead32(base, inner + 4u), ModeRead32(base, inner + 8u),
                 ModeRead32(base, inner + 0xCu));
            LogMode(base, "38C00", X86_MEM32(ctx.esp), 0xFFFFFFFFu, 0xFFFFFFFFu);
        }
        last_mode = mode;
        last_state = state;
        last_flags = flags;
    }
    if (engine_trace) {
        uint32_t engine = X86_MEM32(0x48077Cu);
        static bool first_engine_log = true;
        if (first_engine_log) {
            first_engine_log = false;
            LOGE("ENGINE 38C00 first eng=%08X state=%u flags=%08X", engine,
                 engine ? X86_MEM32(engine + 0x18F0) : 0xFFFFFFFFu,
                 engine ? X86_MEM32(engine + 0x18F4) : 0xFFFFFFFFu);
        }
        static uint32_t last_state = 0xFFFFFFFFu, last_flags = 0xFFFFFFFFu;
        uint32_t state = engine ? X86_MEM32(engine + 0x18F0) : 0xFFFFFFFFu;
        uint32_t flags = engine ? X86_MEM32(engine + 0x18F4) : 0xFFFFFFFFu;
        if (state != last_state || flags != last_flags)
            LOGE("ENGINE 38C00 state=%u flags=%08X eng=%08X", state, flags, engine);
        last_state = state; last_flags = flags;
    }
    if (trace) LOGE("QUEUE 38C00 ENTER count=%u d0=%08X flag=%u", X86_MEM8(0x480703u), X86_MEM32(0x49A800u), X86_MEM32(0x444680u));
    const uint32_t gateBefore = X86_MEM32(0x481614u);
    const uint32_t gateCaller = X86_MEM32(ctx.esp);
    __imp__sub_00038C00(ctx, base);
    LogGateWrite("0x38C00/38D5D", gateBefore, X86_MEM32(0x481614u), gateCaller, base);
    if (FlagBitsTrace()) {
        static uint32_t last_gate = 0xFFFFFFFFu;
        const uint32_t g = X86_MEM32(0x481614u);
        if (g != last_gate) {
            last_gate = g;
            LOGE("GATECLEAR 38C00 gate=%08X frame=%u caller=%08X", g,
                 ModeRead32(base, X86_MEM32(0x480860u)), X86_MEM32(ctx.esp));
        }
    }
    if (trace) LOGE("QUEUE 38C00 LEAVE eax=%u flag=%u", ctx.eax, X86_MEM32(0x444680u));
}


X86_FUNC(__imp__sub_000374B0);
X86_FUNC(sub_000374B0) {
    static const bool trace = std::getenv("XBE_TRACE_SCENE") != nullptr;
    static const bool mt = std::getenv("XBE_TRACE_MENUTICK") != nullptr;
    static unsigned tick = 0;
    if (mt) LOGE("MENUTICK 374B0 ENTER tick=%u caller=%08X teams=%u/%u nav=%u mode=%u state=%u",
                 tick, X86_MEM32(ctx.esp), X86_MEM32(0x46663Cu), X86_MEM32(0x466640u),
                 g_navSeq, X86_MEM32(0x480860u) ? X86_MEM32(X86_MEM32(0x480860u)) : 0,
                 X86_MEM32(0x48077Cu) ? X86_MEM32(X86_MEM32(0x48077Cu) + 0x18F0u) : 0);
    if (trace) LOGE("SCENE 374B0 ENTER caller=%08X", X86_MEM32(ctx.esp));
    __imp__sub_000374B0(ctx, base);
    if (trace) LOGE("SCENE 374B0 LEAVE");
    if (mt) LOGE("MENUTICK 374B0 LEAVE tick=%u teams=%u/%u nav=%u", tick++,
                 X86_MEM32(0x46663Cu), X86_MEM32(0x466640u), g_navSeq);
}
X86_FUNC(__imp__sub_000377F0);
X86_FUNC(sub_000377F0) {
    static const bool trace = std::getenv("XBE_TRACE_SCENE") != nullptr;
    if (trace) LOGE("SCENE 377F0 ENTER caller=%08X", X86_MEM32(ctx.esp));
    __imp__sub_000377F0(ctx, base);
    if (trace) LOGE("SCENE 377F0 LEAVE");
}

// Game scene bootstrap/render instrumentation. 0x3A170 calls 0x1F45E0 (scene/UI setup), builds
// the camera, and activates screen 11 (group 0x0B/screen 0x26). Log under XBE_TRACE_SCENE=1.
X86_FUNC(__imp__sub_0003A170);
X86_FUNC(sub_0003A170) {
    static const bool trace = std::getenv("XBE_TRACE_SCENE") != nullptr;
    if (trace) {
        uint32_t engine = X86_MEM32(0x48077C);
        LOGE("SCENE 3A170 ENTER caller=%08X eax=%08X ebx=%08X state=%u flags=%08X", X86_MEM32(ctx.esp), ctx.eax, ctx.ebx,
             engine ? X86_MEM32(engine + 0x18F0) : 0xFFFFFFFFu, engine ? X86_MEM32(engine + 0x18F4) : 0);
    }
    __imp__sub_0003A170(ctx, base);
    if (trace) LOGE("SCENE 3A170 LEAVE");
}
X86_FUNC(__imp__sub_001F45E0);
X86_FUNC(sub_001F45E0) {
    static const bool trace = std::getenv("XBE_TRACE_SCENE") != nullptr;
    const uint32_t caller = X86_MEM32(ctx.esp);
    if (trace) LOGE("SCENE 1F45E0 ENTER caller=%08X eax=%08X", caller, ctx.eax);
    __imp__sub_001F45E0(ctx, base);
    if (trace) LOGE("SCENE 1F45E0 LEAVE");
}
X86_FUNC(__imp__sub_001F4080);
X86_FUNC(sub_001F4080) {
    static const bool trace = std::getenv("XBE_TRACE_SCENE") != nullptr;
    if (trace) LOGE("SCENE 1F4080 THREAD ENTER caller=%08X", X86_MEM32(ctx.esp));
    __imp__sub_001F4080(ctx, base);
    if (trace) LOGE("SCENE 1F4080 THREAD LEAVE");
}

// Team-select/Play-Now start path: 0x16FF20 dispatches UI events (0x80000006 = activate) to
// 0x16F6B0(mode), whose mode 0 is "Starting Play Now". Log only under XBE_TRACE_START.
X86_FUNC(__imp__sub_0016F6B0);
X86_FUNC(sub_0016F6B0) {
    static const bool trace = std::getenv("XBE_TRACE_START") != nullptr;
    if (trace) LOGE("START 16F6B0 mode=%u caller=%08X", ctx.eax, X86_MEM32(ctx.esp));
    __imp__sub_0016F6B0(ctx, base);
}
X86_FUNC(__imp__sub_0016FF20);
X86_FUNC(sub_0016FF20) {
    static const bool trace = std::getenv("XBE_TRACE_START") != nullptr;
    const uint32_t event = X86_MEM32(ctx.esp + 4);
    if (trace && event >= 0x80000000u)
        LOGE("START 16FF20 event=%08X out=%08X caller=%08X", event, X86_MEM32(ctx.esp + 8),
             X86_MEM32(ctx.esp));
    __imp__sub_0016FF20(ctx, base);
}


// Screen-1 action entry: ecx is the a3 control id, esi the UI event.
// XBE_TRACE_FOCUS is a read-only probe for short-tap focus sweeps.
X86_FUNC(__imp__sub_00161D90);
X86_FUNC(sub_00161D90) {
    static const bool trace = std::getenv("XBE_TRACE_FOCUS") != nullptr;
    if (trace) LOGE("FOCUS 161D90 a3=%08X ctrl=%u event=%08X caller=%08X",
                    ctx.ecx, ctx.ecx & 0xFFFFu, ctx.esi, X86_MEM32(ctx.esp));
    __imp__sub_00161D90(ctx, base);
}

// Game-side UI event handler 0x16A460: event id in EAX, payload in ECX.
// 0x80000013 starts the field scene through 0x64840 (gate 0x481614=1, camera
// 120/20, mode-1 start 0x109B60).
X86_FUNC(__imp__sub_0016A460);
X86_FUNC(sub_0016A460) {
    static const bool trace = std::getenv("XBE_TRACE_GAMEEVENT") != nullptr;
    const uint32_t ev = uint32_t(ctx.eax);
    if (trace && ev >= 0x80000000u) {
        static uint32_t seen[32] = {};
        const uint32_t i = ev & 0x1Fu;
        if (seen[i] < 3) {
            ++seen[i];
            LOGE("GAMEEVENT 16A460 id=%08X ecx=%08X caller=%08X", ev, uint32_t(ctx.ecx), X86_MEM32(ctx.esp));
        }
    }
    __imp__sub_0016A460(ctx, base);
}
// Game-start / field-scene cluster. 0x84DA0 is the game-mode enter; it calls
// 0x84020 -> 0x84070 (gate 0x481614=1 via 0x10CC00, UIStudio group 0xD/0xE),
// but skips that whole path when both controller-assignment bytes
// [0x4808D8+6]/[0x4808D8+7] are -1. Log-only under XBE_TRACE_STARTGAME.
X86_FUNC(__imp__sub_0004D9B0);
X86_FUNC(sub_0004D9B0) {
    if (StartGameTrace()) LOGE("STARTGAME 4D9B0 enter");
    __imp__sub_0004D9B0(ctx, base);
}
X86_FUNC(__imp__sub_00084020);
X86_FUNC(sub_00084020) {
    if (StartGameTrace())
        LOGE("STARTGAME 84020 enter ctl6=%02X ctl7=%02X prof=%08X gate=%02X state=%u",
             X86_MEM8(0x4808D8u + 6u), X86_MEM8(0x4808D8u + 7u), X86_MEM32(0x480808u),
             X86_MEM8(0x481614u),
             X86_MEM32(0x48077Cu) ? X86_MEM32(X86_MEM32(0x48077Cu) + 0x18F0u) : 0u);
    __imp__sub_00084020(ctx, base);
}
// Mode-4 field/game start handler 0x6FBB0. Log the gate inputs when the mode
// manager is at mode 4 (XBE_TRACE_STARTGAME), rate-limited by change.
// Attract-mode input-prompt scan. 0x4F8D0(key=ESI, engine=EDI) returns
// engine[0x18D0] < entry.time for the record whose key matches; 0x6F8C0 scores
// the input and a random decides the mode-4 field-demo start. Log keys/results
// and dump the prompt table once at mode 4 (XBE_TRACE_STARTGAME).
X86_FUNC(__imp__sub_0004F8D0);
X86_FUNC(sub_0004F8D0) {
    const bool trace = StartGameTrace();
    uint32_t k = 0, edi = 0;
    if (trace) { k = uint32_t(ctx.esi); edi = uint32_t(ctx.edi); }
    __imp__sub_0004F8D0(ctx, base);
    if (trace && edi) {
        const uint32_t mgr = X86_MEM32(0x480860u);
        if (mgr && X86_MEM32(mgr) == 4) {
            static uint32_t seen[64] = {};
            if (k < 64 && !seen[k]) {
                seen[k] = 1;
                LOGE("STARTGAME 4F8D0 scan key=%02X ret=%u clock=%d", k, uint32_t(ctx.eax) & 1u,
                     int32_t(X86_MEM32(edi + 0x18D0u)));
            }
        }
    }
}
X86_FUNC(__imp__sub_0006F8C0);
X86_FUNC(sub_0006F8C0) {
    if (StartGameTrace()) {
        const uint32_t mgr = X86_MEM32(0x480860u);
        if (mgr && X86_MEM32(mgr) == 4) {
            static bool dumped = false;
            if (!dumped) {
                dumped = true;
                const uint32_t edi = uint32_t(ctx.edi);
                if (edi) {
                    LOGE("STARTGAME 6F8C0 table eng=%08X clock=%d", edi, int32_t(X86_MEM32(edi + 0x18D0u)));
                    for (uint32_t i = 0; i < 40; i++) {
                        const uint32_t rec = edi + 0x1918u + i * 0x18u;
                        const uint32_t code = X86_MEM32(rec), t = X86_MEM32(rec + 4u);
                        if (code < 0x100u)
                            LOGE("STARTGAME 6F8C0 rec[%02u] code=%02X time=%d", i, code, int32_t(t));
                    }
                }
            }
        }
    }
    __imp__sub_0006F8C0(ctx, base);
    if (StartGameTrace()) {
        static uint32_t last_ret = 0xFFFFFFFFu;
        const uint32_t ret = uint32_t(ctx.eax) & 1u;
        if (ret != last_ret) { last_ret = ret; LOGE("STARTGAME 6F8C0 ret=%u", ret); }
    }
}
X86_FUNC(__imp__sub_0006FBB0);
X86_FUNC(sub_0006FBB0) {
    if (StartGameTrace()) {
        const uint32_t mgr = X86_MEM32(0x480860u);
        const uint32_t mode = mgr ? X86_MEM32(mgr) : 0xFFFFFFFFu;
        if (mode == 4) {
            static uint32_t last_key = 0xFFFFFFFFu;
            const uint32_t c78 = X86_MEM32(0x48077Cu);
            const uint32_t fl = c78 ? X86_MEM32(c78 + 0x18F4u) : 0u;
            const uint32_t st = c78 ? X86_MEM32(c78 + 0x18F0u) : 0u;
            const uint32_t prof = X86_MEM32(0x480808u);
            const uint32_t p22 = prof ? X86_MEM8(prof + 0x22u) : 0xFEu;
            const uint32_t p1 = X86_MEM32(ctx.esp + 4u);
            const uint32_t cntp = X86_MEM32(0x480C78u);
            const uint32_t cntv = cntp ? X86_MEM32(cntp) : 0xFFFFFFFFu;
            const uint32_t b17 = p1 ? X86_MEM8(p1 + 0x17u) : 0xFFu;
            const uint32_t key = (p22 << 24) ^ (fl & 0x00000F80u) ^ (st << 8) ^ (b17 & 8u) ^ (cntv & 0xFFu);
            if (key != last_key) {
                last_key = key;
                LOGE("STARTGAME 6FBB0 mode=4 p1=%08X prof=%08X p22=%02X f8fc6=%02X engflags=%08X state=%u "
                     "cntp=%08X cntv=%u b17=%02X j=%02X%02X%02X%02X%02X f=%02X%02X%02X",
                     p1, prof, p22, X86_MEM8(0x448FC6u), fl, st, cntp, cntv, b17,
                     X86_MEM8(0x4661A0u), X86_MEM8(0x4661B8u), X86_MEM8(0x4661D0u),
                     X86_MEM8(0x4661E8u), X86_MEM8(0x466200u), X86_MEM8(0x480751u),
                     X86_MEM8(0x480756u), X86_MEM8(0x480765u));
            }
        }
    }
    __imp__sub_0006FBB0(ctx, base);
    if (StartGameTrace()) {
        static uint32_t last_ret = 0xFFFFFFFFu;
        const uint32_t ret = uint32_t(ctx.eax) & 1u;
        if (ret != last_ret) { last_ret = ret; LOGE("STARTGAME 6FBB0 ret=%u", ret); }
    }
}
X86_FUNC(__imp__sub_00084070);
X86_FUNC(sub_00084070) {
    if (StartGameTrace())
        LOGE("STARTGAME 84070 enter prof=%08X p22=%02X gate=%02X",
             X86_MEM32(0x480808u), X86_MEM8(0x480808u) ? X86_MEM8(X86_MEM32(0x480808u) + 0x22u) : 0xFFu,
             X86_MEM8(0x481614u));
    __imp__sub_00084070(ctx, base);
    if (StartGameTrace()) LOGE("STARTGAME 84070 leave gate=%02X", X86_MEM8(0x481614u));
}
X86_FUNC(__imp__sub_0004D5B0);
X86_FUNC(sub_0004D5B0) {
    uint32_t engine = X86_MEM32(0x48077C);
    static const bool trace = std::getenv("XBE_TRACE_ENGINE") != nullptr;
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4D5B0 enter state=%u flags=%08X caller=%08X",
             engine ? X86_MEM32(engine + 0x18F0u) : 0u,
             engine ? X86_MEM32(engine + 0x18F4u) : 0u, X86_MEM32(ctx.esp));
    if (trace && engine) LOGE("ENGINE 4D5B0 enter state=%u flags=%08X", X86_MEM32(engine + 0x18F0), X86_MEM32(engine + 0x18F4));
    const uint32_t gateBefore = X86_MEM32(0x481614u);
    const uint32_t gateCaller = X86_MEM32(ctx.esp);
    __imp__sub_0004D5B0(ctx, base);
    LogGateWrite("0x4D5B0/4D5D7", gateBefore, X86_MEM32(0x481614u), gateCaller, base);
    if (FlagBitsTrace())
        LOGE("FLAGBIT 4D5B0 leave state=%u flags=%08X f481614=%08X",
             engine ? X86_MEM32(engine + 0x18F0u) : 0u,
             engine ? X86_MEM32(engine + 0x18F4u) : 0u, X86_MEM32(0x481614u));
    if (trace && engine) LOGE("ENGINE 4D5B0 leave state=%u flags=%08X", X86_MEM32(engine + 0x18F0), X86_MEM32(engine + 0x18F4));
}
// Registered UIStudio callback 0x1B7110. Its [esp+8] low word selects the screen (case 0 is the
// front-end/team-select path). Log high UI event ids only for screen 0 under XBE_TRACE_UI_EVENTS.
X86_FUNC(__imp__sub_001B7110);
X86_FUNC(sub_001B7110) {
    static const bool trace = std::getenv("XBE_TRACE_UI_EVENTS") != nullptr;
    const uint32_t event = X86_MEM32(ctx.esp + 4);
    const uint32_t screen = X86_MEM32(ctx.esp + 8) & 0xFFFFu;
    const uint32_t a3 = X86_MEM32(ctx.esp + 0xC);
    if (Phase1Trace() && screen == 11u && event >= 0x80000000u && event != 0x80000004u)
        LOGE("P1 UIEVENT t=%llu event=%08X screen=%u control=%u a3=%08X a4=%08X a5=%08X caller=%08X",
             (unsigned long long)Phase1Ms(), event, screen, a3 & 0xFFFFu, a3,
             X86_MEM32(ctx.esp + 0x10u), X86_MEM32(ctx.esp + 0x14u), X86_MEM32(ctx.esp));
    if (trace && screen == 1u && event == 0x80000006u && (a3 & 1u) == 1u)
        LOGI("TEAMSEL stage2_seen a3=%08X team=%u", a3, X86_MEM32(0x466640u));
    if (event == 0x80000000u && screen == 1u) g_teamSelectSeen = true;
    if (screen == 14u) g_playCallSeen = true;
    if (trace && event >= 0x80000000u && event != 0x80000004u) {  // ignore the per-frame no-op poll
        const uint32_t c78p = X86_MEM32(0x480C78u);
        const uint32_t b40 = (c78p >= 0x80000000u && c78p < 0x84000000u) ? X86_MEM8(c78p + 0x40u) : 0xFFu;
        LOGE("UIEVENT event=%08X screen=%u a3=%08X a4=%08X a5=%08X a6=%08X b40=%02X caller=%08X",
             event, screen, X86_MEM32(ctx.esp + 0xC), X86_MEM32(ctx.esp + 0x10),
             X86_MEM32(ctx.esp + 0x14), X86_MEM32(ctx.esp + 0x18), b40, X86_MEM32(ctx.esp));
    }
    __imp__sub_001B7110(ctx, base);
}

// XAPI process startup (0x2C4DA5) maps T: and U: through 0x2C4A5A(title id, ...).
// NCAA_TRACE_XAPIINIT=1 logs both and the mapper's NTSTATUS.
X86_FUNC(__imp__sub_002C4DA5);
X86_FUNC(sub_002C4DA5) {
    static const bool trace = std::getenv("NCAA_TRACE_XAPIINIT") != nullptr;
    if (trace) LOGI("XAPIINIT 2C4DA5 enter initflags=%08X", X86_MEM32(0x10124u));
    __imp__sub_002C4DA5(ctx, base);
    if (trace) LOGI("XAPIINIT 2C4DA5 leave eax=%08X", ctx.eax);
}
X86_FUNC(__imp__sub_002C4A5A);
X86_FUNC(sub_002C4A5A) {
    static const bool trace = std::getenv("NCAA_TRACE_XAPIINIT") != nullptr;
    const uint32_t title = X86_MEM32(ctx.esp + 4);
    __imp__sub_002C4A5A(ctx, base);
    if (trace) LOGI("XAPIINIT map title drives title=%08X status=%08X", title, ctx.eax);
}
X86_FUNC(__imp__sub_002BFD49);
X86_FUNC(sub_002BFD49) {
    static const bool trace = std::getenv("NCAA_TRACE_XAPIINIT") != nullptr;
    const uint32_t a0 = X86_MEM32(ctx.esp + 4), a1 = X86_MEM32(ctx.esp + 8), a2 = X86_MEM32(ctx.esp + 12);
    __imp__sub_002BFD49(ctx, base);
    if (trace) LOGI("XAPIINIT 002BFD49 a=%08X %08X %08X eax=%08X", a0, a1, a2, ctx.eax);
}
// XAPI startup's disc authentication (reads the DVD drive's security page and the disc's signed
// security sector). A recompiled title runs without a disc, so it does not run: report success
// and let the startup go on to map T: and U: (0x2C4A5A) as it would on a console.
X86_FUNC(sub_002C4BCB) {
    (void)base;
    if (std::getenv("NCAA_TRACE_XAPIINIT")) LOGI("XAPIINIT disc check skipped");
    ctx.eax = 0;
    ctx.esp += 4;  // ret: pop the return address
}
X86_FUNC(__imp__sub_002C4D94);
X86_FUNC(sub_002C4D94) {
    static const bool trace = std::getenv("NCAA_TRACE_XAPIINIT") != nullptr;
    const uint32_t a0 = X86_MEM32(ctx.esp + 4), a1 = X86_MEM32(ctx.esp + 8), a2 = X86_MEM32(ctx.esp + 12);
    __imp__sub_002C4D94(ctx, base);
    if (trace) LOGI("XAPIINIT 002C4D94 a=%08X %08X %08X eax=%08X", a0, a1, a2, ctx.eax);
}
X86_FUNC(__imp__sub_002C4AAF);
X86_FUNC(sub_002C4AAF) {
    static const bool trace = std::getenv("NCAA_TRACE_XAPIINIT") != nullptr;
    const uint32_t a0 = X86_MEM32(ctx.esp + 4), a1 = X86_MEM32(ctx.esp + 8), a2 = X86_MEM32(ctx.esp + 12);
    __imp__sub_002C4AAF(ctx, base);
    if (trace) LOGI("XAPIINIT 002C4AAF a=%08X %08X %08X eax=%08X", a0, a1, a2, ctx.eax);
}

// UI script command handler 0x172400 (called from the UIStudio callback 0x1B7110 with the command
// id in eax and the result slot in ebx). Commands 0x187/0x186/0x188 keep a storage message such as
// "Loading settings from hard disk." on screen for a minimum time: 0x187 records the game clock
// (0x22B5B0, 1/60 s from GetTickCount) at [0x466A14], and 0x186, polled each frame, reports 1
// until more than 162 ticks (2.7 s) have passed. The load itself has finished by then. With
// skip_message_hold the poll reports 0 at once, so the message closes when the work is done;
// skip_message_hold = false keeps the original wait. See docs/porting-policy.md.
X86_FUNC(__imp__sub_00172400);
X86_FUNC(sub_00172400) {
    if (g_skip_message_hold && ctx.eax == 0x186u) {
        X86_MEM32(ctx.ebx) = 0;  // the minimum display time has passed
        ctx.esp += 4;            // ret: pop the return address
        return;
    }
    __imp__sub_00172400(ctx, base);
}

// Storage popups. The message builder 0x1F1110 (id and parameter on the stack) writes the popup's
// text to the buffer in edx and its button list ("|^OK", "|Yes|^No", ...) to the buffer in ecx.
// Progress messages (Checking, Loading, Saving, Deleting: ids 0x00-0x02, 0x11, 0x43) have no
// buttons. UIStudio draws the progress popup, with its dimmed backdrop, as screen 8 layer 4 of the
// screen stack that 0x256650 walks, each entry drawn by 0x2553E0 from 0x2566E1; questions and errors
// use other screens (a Dynasty question is screen 12, layer 43). Screen 8 has other layers that are
// whole screens, not popups: the Load Dynasty "Location" picker is 8/3 and 8/6, opened right after a
// progress message, so only layer 4 is ever hidden. The game may build the next message
// while screen 8 is up, so the decision is taken once, when screen 8 appears, from the message
// built just before it, and held until screen 8 leaves its stack. With hide_progress_popups, screen
// 8 is not drawn while that decision says progress. The popup's script still runs: the work and the
// timing are unchanged. NCAA_TRACE_POPUPS logs the messages and the screens of each stack.
namespace {
bool g_last_progress = false;  // the last message built has text and no buttons
bool g_hide_popup = false;     // the popup (screen 8 layer 4) is up and was opened for a progress message
bool GuestEmpty(uint8_t* base, uint32_t p) { return p < 0x10000u || X86_MEM8(p) == 0; }
}  // namespace
// fast_boot_storage: after START on the title screen the game runs its storage checks and settings load behind
// hidden progress popups for about 6 s of game time, mostly timed waits, with the title screen held still. Until the
// main menu has appeared once, the game clock runs 8x while such a popup is up and returns to 1x when it closes; the
// clock carries on without a jump (kernel::SetTimeScale). Later popups (Dynasty saves and loads) keep normal time.
static void FastBootClock(bool hidden_progress) {
    static bool fast = false, done = false;
    if (done) return;
    if (g_main_menu_ms.load() != 0 || !g_fast_boot_storage) {
        done = true;
        if (fast) { kernel::SetTimeScale(1.0); fast = false; LOGI("fast boot: main menu, clock 1x"); }
        return;
    }
    if (hidden_progress != fast) {
        fast = hidden_progress;
        kernel::SetTimeScale(fast ? 8.0 : 1.0);
        LOGI("fast boot: storage popup %s, clock %s", fast ? "up" : "closed", fast ? "8x" : "1x");
    }
}
X86_FUNC(__imp__sub_001F1110);
X86_FUNC(sub_001F1110) {
    const uint32_t text = ctx.edx, buttons = ctx.ecx, id = X86_MEM32(ctx.esp + 4), caller = X86_MEM32(ctx.esp);
    __imp__sub_001F1110(ctx, base);
    g_last_progress = !GuestEmpty(base, text) && GuestEmpty(base, buttons);
    static const bool trace = std::getenv("NCAA_TRACE_POPUPS") != nullptr;
    if (trace) LOGI("popup: message %02X from %08X, %s", id, caller, g_last_progress ? "progress" : "with buttons");
}
X86_FUNC(__imp__sub_00256650);
X86_FUNC(sub_00256650) {
    // Several stacks are drawn each frame: follow the one that holds screen 8.
    static uint32_t popup_stack = 0;
    const uint32_t stack = X86_MEM32(ctx.esp + 4), n = X86_MEM32(stack + 0x38), entries = X86_MEM32(stack + 0x3C);
    bool popup = false;
    for (uint32_t i = 0; i < n && i < 64; i++)
        popup |= X86_MEM16(entries + i * 0x14 + 4) == 8 && X86_MEM16(entries + i * 0x14 + 6) == 4;
    static const bool trace = std::getenv("NCAA_TRACE_POPUPS") != nullptr;
    if (trace && n) {  // the screens of each populated stack, when they change
        static std::unordered_map<uint32_t, std::string> last;
        std::string list;
        for (uint32_t i = 0; i < n && i < 16; i++)
            list += " " + std::to_string(X86_MEM16(entries + i * 0x14 + 4)) + "/" + std::to_string(X86_MEM16(entries + i * 0x14 + 6));
        if (last[stack] != list) { last[stack] = list; LOGI("popup: stack %08X:%s", stack, list.c_str()); }
    }
    if (popup && !popup_stack) {
        popup_stack = stack;
        g_hide_popup = g_last_progress;
        if (trace) LOGI("popup: screen 8 opened on stack %08X, %s", stack, g_hide_popup ? "progress" : "not progress");
    } else if (!popup && stack == popup_stack) {
        popup_stack = 0;
        g_hide_popup = false;
    }
    FastBootClock(g_hide_popup && g_hide_progress_popups);
    __imp__sub_00256650(ctx, base);
}
X86_FUNC(__imp__sub_002553E0);
X86_FUNC(sub_002553E0) {
    if (g_hide_progress_popups && g_hide_popup && X86_MEM32(ctx.esp) == 0x2566E6u &&
        X86_MEM16(X86_MEM32(ctx.esp + 8) + 4) == 8 && X86_MEM16(X86_MEM32(ctx.esp + 8) + 6) == 4) {
        ctx.esp += 4;  // ret: pop the return address (the caller pops the arguments)
        return;
    }
    __imp__sub_002553E0(ctx, base);
}

// XBE_TRACE_UI_IMAGES=1: logs each image a UI image node (type 0, handler 0x2E3710) draws, the first time it is
// drawn: the image reference at +4 is the image set (high 16 bits) and the frame (low 16 bits). The main menu's
// legend icons are set 4, frames 0-3 (Y, X, B, A).
X86_FUNC(__imp__sub_002E3710);
X86_FUNC(sub_002E3710) {
    static const bool trace = std::getenv("XBE_TRACE_UI_IMAGES") != nullptr;
    if (trace && X86_MEM32(ctx.esp + 8) == 0xFFFFFFFEu) {
        const uint32_t n = X86_MEM32(ctx.esp + 4);
        if (n && (X86_MEM32(n) & 0xFFFF) == 0x4003) {
            static std::mutex lock;
            static std::unordered_set<uint32_t> seen;
            const uint32_t ref = X86_MEM32(n + 4);
            std::lock_guard<std::mutex> guard(lock);
            if (seen.insert(ref).second) LOGI("UIIMAGE set %u frame %u node %08X", ref >> 16, ref & 0xFFFF, n);
        }
    }
    __imp__sub_002E3710(ctx, base);
}

// Team-logo texture swap 0x215520 (ecx = the loaded logo pack, eax = the model, [esp+4] = the model's material, [esp+8]
// = the logo pack's material). It copies the logo's pixels into the texture that the material's entry names, then
// re-initialises the model's 0x2C-byte texture record for that material through 0x21E9E0, but indexes the records,
// which are numbered by material, with the entry's texture index. The two agree until a pack reuses a texture: the
// locker-room tunnel pack's material 11 reuses texture 10, so the logo slot, material 14 (texture 13), re-initialised
// record 13, the ceiling light's (texture 12), and the light drew the logo's pixels with its own grey palette:
// speckles where real hardware shows a fluorescent tube. The copy runs unchanged; afterwards the re-initialised
// record goes to the material asked for and the other record gets its previous contents back.
X86_FUNC(__imp__sub_00215520);
X86_FUNC(sub_00215520) {
    const uint32_t model = X86_MEM32(ctx.eax + 0x64);
    const uint32_t material = X86_MEM32(ctx.esp + 4) & 0xFFFF;
    const uint32_t list = model ? X86_MEM32(model + 0x28) : 0;
    const uint32_t records = model ? X86_MEM32(model + 0x14) : 0;
    uint32_t texture = material;
    if (list && records) texture = X86_MEM16(X86_MEM32(list + 0x14) + material * 12 + 4);  // 0x253F70's entry, word +4
    uint32_t saved[11] = {};
    const bool fix = list && records && texture != material;
    if (fix)
        for (int i = 0; i < 11; i++) saved[i] = X86_MEM32(records + texture * 0x2C + i * 4);
    __imp__sub_00215520(ctx, base);
    if (fix) {
        static bool logged = false;
        if (!logged) { logged = true; LOGI("logo swap: model %08X material %u record kept, record %u restored", model, material, texture); }
        for (int i = 0; i < 11; i++) {
            X86_MEM32(records + material * 0x2C + i * 4) = X86_MEM32(records + texture * 0x2C + i * 4);
            X86_MEM32(records + texture * 0x2C + i * 4) = saved[i];
        }
    }
}
