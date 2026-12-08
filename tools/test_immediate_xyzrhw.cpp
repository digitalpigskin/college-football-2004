// Exercise the actual immediate-mode HLE and vertex assembler with a recording backend.
// TMPDIR="$PWD/runlogs" clang++ -std=c++20 -O0 -ffunction-sections -fdata-sections \
//   -Isdk/runtime -Igenerated/game tools/test_immediate_xyzrhw.cpp sdk/runtime/gpu/vertex.cpp \
//   -Wl,--gc-sections -o runlogs/test_immediate_xyzrhw && runlogs/test_immediate_xyzrhw
#include "../sdk/runtime/xdk/d3d8.cpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace kernel { uint8_t* g_base = nullptr; }
namespace mem {
uint32_t AllocContiguous(uint32_t, uint32_t, uint32_t, uint32_t) { return 0x100000; }
uint32_t AllocSystem(uint32_t, uint32_t) { return 0x80000; }
uint32_t PhysicalFromVirtual(uint32_t va) { return va; }
uint32_t VirtualFromPhysical(uint32_t pa) { return pa; }
}
namespace logx { void Write(Level, const char*, ...) {} }
namespace app { float HostAspect() { return 0; } }
namespace gpu { void SurfaceSize(const Surface&, uint32_t& w, uint32_t& h) { w = h = 0; } }

struct RecordingBackend final : gpu::Backend {
    struct Draw {
        std::shared_ptr<gpu::VertexShader> layout;
        bool assembled = false, pretransformed = false;
        uint16_t regs = 0;
        float position[4]{};
    };
    std::vector<Draw> draws;

    bool Init(uint32_t, uint32_t) override { return true; }
    void Clear(const gpu::State&, uint32_t, const uint8_t*, uint32_t, uint32_t, float, uint32_t) override {}
    void Draw(const gpu::State& state, uint32_t prim, uint32_t start, uint32_t count, const uint8_t* indices) override {
        gpu::Assembled vertices;
        struct Draw record;
        record.layout = state.vs;
        record.assembled = gpu::Assemble(state, prim, start, count, indices, vertices);
        record.pretransformed = vertices.pretransformed;
        record.regs = vertices.regs;
        if (record.assembled && vertices.buffer_count)
            std::memcpy(record.position, vertices.buffers[0].src + vertices.elements[0].offset, sizeof(record.position));
        draws.push_back(record);
    }
    void Copy(const gpu::Surface&, const gpu::Surface&, uint32_t, uint32_t, uint32_t) override {}
    void Present(const gpu::Surface&) override {}
    void Sync(uint32_t, uint32_t) override {}
    void SyncLate(uint32_t, uint32_t) override {}
    void Flush() override {}
    void SetGamma(const uint8_t*) override {}
};

int main() {
    std::vector<uint8_t> guest(8u << 20);
    kernel::g_base = guest.data();
    auto backend = std::make_unique<RecordingBackend>();
    auto* recorder = backend.get();
    d3d::g_backend = std::move(backend);

    auto submit = [&](uint32_t handle, const std::shared_ptr<gpu::VertexShader>& shader) {
        d3d::Set(d3d::g_state.vs_handle, handle);
        d3d::Set(d3d::g_state.vs, shader);
        d3d::g_im_prim = 6;
        d3d::g_im_mask = (1u << 0) | (1u << 3) | (1u << 9);
        d3d::g_im_vertices.assign(4 * 64, 0);
        for (int n = 0; n < 4; ++n) {
            float* v = d3d::g_im_vertices.data() + n * 64;
            v[0] = 10.0f + n; v[1] = 20.0f; v[2] = 0.5f; v[3] = 2.0f;
            v[3 * 4] = 1.0f; v[9 * 4] = 0.25f;
        }
        d3d::EndPrimitive();
        return d3d::g_state.vs_handle == handle && d3d::g_state.vs == shader;
    };

    if (!submit(0x2C4, nullptr) || !submit(0x2C2, nullptr) || !submit(0x2C4, nullptr)) return 1;
    auto program = std::make_shared<gpu::VertexShader>();
    program->program = {1, 2, 3, 4};
    if (!submit(0x1001, program) || recorder->draws.size() != 4) return 2;
    const auto& a = recorder->draws[0];
    const auto& b = recorder->draws[1];
    const auto& c = recorder->draws[2];
    const auto& d = recorder->draws[3];
    for (const auto& draw : recorder->draws) {
        if (!draw.assembled || draw.regs != 0x0209 || draw.position[0] != 10.0f ||
            draw.position[1] != 20.0f || draw.position[2] != 0.5f || draw.position[3] != 2.0f) return 3;
    }
    if (!a.pretransformed || b.pretransformed || !c.pretransformed || d.pretransformed) return 4;
    if (a.layout == b.layout || a.layout != c.layout || d.layout->program != program->program) return 5;
    std::puts("Immediate XYZRHW, XYZ and programmable layouts retain their distinct transforms");
    return 0;
}
