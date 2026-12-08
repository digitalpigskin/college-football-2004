// Exercise the actual HLE setters against the recompiled XDK 5455 getter.
// Build from the project root (runlogs exists and avoids the /tmp user quota):
// TMPDIR="$PWD/runlogs" clang++ -std=c++20 -O0 -ffunction-sections -fdata-sections \
//   -Wno-parentheses-equality -Isdk/runtime -Igenerated/game \
//   tools/test_d3d_constant_shadow.cpp generated/game/x86_recomp.0.cpp \
//   -Wl,--gc-sections -o runlogs/test_d3d_constant_shadow && runlogs/test_d3d_constant_shadow
#include "../sdk/runtime/xdk/d3d8.cpp"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace kernel { uint8_t* g_base = nullptr; }
namespace app { float HostAspect() { return 0; } }
namespace gpu { void SurfaceSize(const Surface&, uint32_t& w, uint32_t& h) { w = h = 0; } }
namespace logx { void Write(Level, const char*, ...) {} }

X86_EXTERN_FUNC(__imp__sub_000188D0);

int main() {
    std::array<uint8_t, 0x80000> guest{};
    kernel::g_base = guest.data();
    constexpr uint32_t stack = 0x70000, input = 0x71000, output = 0x72000;
    const std::array<float, 4> colour{0.2f, 0.5f, 0.75f, 1.0f};
    std::memcpy(kernel::HostPtr(input), colour.data(), sizeof(colour));
    X86Context ctx{};
    ctx.esp = stack; ctx.ecx = 174; ctx.edx = input;
    GUEST(D3DDevice_SetVertexShaderConstant1)(ctx, guest.data());
    if (ctx.esp != stack + 4) return 1;

    // GetVertexShaderConstant takes D3D c78 and returns the original 16 bytes.
    ctx.esp = stack;
    kernel::W32(stack + 4, 78); kernel::W32(stack + 8, output); kernel::W32(stack + 12, 1);
    __imp__sub_000188D0(ctx, guest.data());
    if (ctx.esp != stack + 16 || std::memcmp(kernel::HostPtr(output), colour.data(), 16)) return 2;

    std::array<std::array<float, 4>, 4> matrices{{
        {{1, 2, 3, 4}}, {{5, 6, 7, 8}}, {{9, 10, 11, 12}}, {{13, 14, 15, 16}}
    }};
    std::memcpy(kernel::HostPtr(input), matrices.data(), sizeof(matrices));
    ctx.esp = stack; ctx.ecx = 101; ctx.edx = input;
    GUEST(D3DDevice_SetVertexShaderConstant4)(ctx, guest.data());
    if (ctx.esp != stack + 4) return 3;
    ctx.esp = stack;
    kernel::W32(stack + 4, 5); kernel::W32(stack + 8, output); kernel::W32(stack + 12, 4);
    __imp__sub_000188D0(ctx, guest.data());
    if (std::memcmp(kernel::HostPtr(output), matrices.data(), sizeof(matrices))) return 4;

    // Fast changes the GPU value only; it has no stack argument and does not
    // update the getter's shadow in the original 5455 implementation.
    ctx.esp = stack; ctx.ecx = 174; ctx.edx = input;
    GUEST(D3DDevice_SetVertexShaderConstant1Fast)(ctx, guest.data());
    if (ctx.esp != stack + 4) return 5;
    ctx.esp = stack;
    kernel::W32(stack + 4, 78); kernel::W32(stack + 8, output); kernel::W32(stack + 12, 1);
    __imp__sub_000188D0(ctx, guest.data());
    if (std::memcmp(kernel::HostPtr(output), colour.data(), 16)) return 6;
    if (std::memcmp(d3d::g_state.vsc[174].data(), matrices[0].data(), 16)) return 7;

    // All four inputs are loaded before writes when source and shadow overlap.
    const uint32_t shadow = SYM(D3D_VertexConstantShadow) + 160 * 16;
    std::memcpy(kernel::HostPtr(shadow), matrices.data(), sizeof(matrices));
    ctx.esp = stack; ctx.ecx = 161; ctx.edx = shadow;
    GUEST(D3DDevice_SetVertexShaderConstant4)(ctx, guest.data());
    ctx.esp = stack;
    kernel::W32(stack + 4, 65); kernel::W32(stack + 8, output); kernel::W32(stack + 12, 4);
    __imp__sub_000188D0(ctx, guest.data());
    if (std::memcmp(kernel::HostPtr(output), matrices.data(), sizeof(matrices))) return 8;

    std::puts("XDK vertex constants: mirrored setters, getter and fastcall agree");
    return 0;
}
