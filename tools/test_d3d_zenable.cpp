// Compare the original XDK 5455 Z-enable packets with the HLE's state, then
// check that the real render-thread recorder delivers successive changes in order.
// Build after regenerating image_symbols.h from config/game.toml:
// TMPDIR="$PWD/runlogs" clang++ -std=c++20 -O0 -msse4.1 -ffunction-sections -fdata-sections \
//   -Wno-parentheses-equality -Isdk/runtime -Igenerated/game tools/test_d3d_zenable.cpp \
//   generated/game/x86_recomp.0.cpp sdk/runtime/gpu/render_thread.cpp -pthread \
//   -Wl,--gc-sections -o runlogs/test_d3d_zenable && runlogs/test_d3d_zenable
#include "../sdk/runtime/xdk/d3d8.cpp"

#include <array>
#include <cstdio>
#include <vector>

namespace kernel { uint8_t* g_base = nullptr; }
namespace mem {
uint32_t AllocSystem(uint32_t, uint32_t) { return 0x100000; }
uint32_t AllocContiguous(uint32_t, uint32_t, uint32_t, uint32_t) { return 0xA0000; }
void FreeContiguous(uint32_t) {}
uint32_t PhysicalFromVirtual(uint32_t va) { return va; }
uint32_t VirtualFromPhysical(uint32_t pa) { return pa; }
}
namespace logx { void Write(Level, const char*, ...) {} }
namespace app { float HostAspect() { return 0; } }
namespace gpu { void SurfaceSize(const Surface&, uint32_t& w, uint32_t& h) { w = h = 0; } }

X86_EXTERN_FUNC(__imp__sub_00017880);
static_assert(HAS_D3DDevice_SetRenderState_ZEnable && SYM(D3DDevice_SetRenderState_ZEnable) == 0x17880);
static_assert(gpu::kRsZEnable == 143);

struct RecordingBackend final : gpu::Backend {
    struct Sample { uint32_t requested, depth_data; bool has_depth; };
    std::vector<Sample> samples;

    bool Init(uint32_t, uint32_t) override { return true; }
    void Clear(const gpu::State&, uint32_t, const uint8_t*, uint32_t, uint32_t, float, uint32_t) override {}
    void Draw(const gpu::State& s, uint32_t, uint32_t, uint32_t, const uint8_t*) override {
        samples.push_back({s.rs[gpu::kRsZEnable], s.zs.data, s.zs.header != 0});
    }
    void Copy(const gpu::Surface&, const gpu::Surface&, uint32_t, uint32_t, uint32_t) override {}
    void Present(const gpu::Surface&) override {}
    void Sync(uint32_t, uint32_t) override {}
    void SyncLate(uint32_t, uint32_t) override {}
    void Flush() override {}
    void SetGamma(const uint8_t*) override {}
};

int main() {
    std::vector<uint8_t> guest(4u << 20);
    kernel::g_base = guest.data();
    constexpr uint32_t stack = 0x70000, push = 0x80000, depth = 0x90000;
    constexpr uint32_t shadow = 0x319FC;
    kernel::W32(0x31A58, d3d::kDevice);
    kernel::W32(d3d::kDevice + 4, push + 0x1000);

    // The unmodified guest stores the requested state even when there is no
    // depth surface, but emits a disabled hardware test in that case.
    for (uint32_t has_depth : {0u, 1u}) {
        for (uint32_t enabled : {0u, 1u}) {
            kernel::W32(d3d::kDevice, push);
            kernel::W32(d3d::kDevice + d3d::kDevDepth, has_depth ? depth : 0);
            kernel::W32(shadow, 0);
            kernel::W32(0x31908, 0x1234);
            kernel::W32(stack + 4, enabled);
            X86Context ctx{};
            ctx.esp = stack;
            ctx.esi = 0x12345678;
            __imp__sub_00017880(ctx, guest.data());
            if (ctx.esp != stack + 8 || ctx.esi != 0x12345678 || kernel::R32(shadow) != enabled ||
                kernel::R32(push) != 0x4030C || kernel::R32(push + 4) != (enabled && has_depth) ||
                kernel::R32(push + 8) != 0x41D78 || kernel::R32(push + 12) != 0x1234) return 1;
        }
    }

    d3d::g_state_data = gpu::State{};
    kernel::W32(shadow, 0);
    auto inner = std::make_unique<RecordingBackend>();
    auto* recording = inner.get();
    auto threaded = gpu::CreateThreadedBackend(std::move(inner));
    auto draw = [&] {
        d3d::SyncDeferred();
        threaded->Draw(d3d::g_state, 4, 0, 1, nullptr);
    };
    auto direct = [&](uint32_t enabled) {
        X86Context ctx{};
        ctx.esp = stack;
        kernel::W32(stack + 4, enabled);
        GUEST(D3DDevice_SetRenderState_ZEnable)(ctx, guest.data());
        return ctx.esp == stack + 8 && kernel::R32(shadow) == enabled;
    };
    draw();
    if (!direct(1)) return 2;
    draw(); // enabled request with no depth surface
    kernel::W32(depth, 0x50000);
    d3d::Set(d3d::g_state.zs, {depth, 0x123000, 0, 0});
    draw(); // attaching depth preserves the requested state
    if (!direct(0)) return 3;
    draw();
    if (!direct(1)) return 4;
    draw();
    X86Context ctx{};
    ctx.esp = stack;
    kernel::W32(stack + 4, 143);
    kernel::W32(stack + 8, 0);
    GUEST(D3DDevice_SetRenderStateNotInline)(ctx, guest.data());
    if (ctx.esp != stack + 12 || kernel::R32(shadow) != 0) return 5;
    draw();
    threaded->Flush();

    constexpr std::array<uint32_t, 6> expected{0, 1, 1, 0, 1, 0};
    if (recording->samples.size() != expected.size()) return 6;
    for (size_t i = 0; i < expected.size(); ++i) {
        const auto& s = recording->samples[i];
        if (s.requested != expected[i] || s.has_depth != (i >= 2) ||
            (s.has_depth && s.depth_data != 0x123000)) return 7;
    }
    threaded.reset();
    std::puts("XDK Z-enable shadow, depth-surface gating and ordered renderer state agree");
    return 0;
}
