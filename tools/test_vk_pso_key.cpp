// Regression for Vulkan's baked vertex-binding strides. Run with:
// clang++ -std=c++20 -ffunction-sections -fdata-sections -Isdk/runtime -Ivendor/vulkan-headers/include \
//   tools/test_vk_pso_key.cpp -Wl,--gc-sections -o local/test_vk_pso_key && local/test_vk_pso_key
// Include the implementation so this checks the actual private key builder.
#include "../sdk/runtime/gpu/vulkan.cpp"

#include <cstdio>
#include <cstring>

int main() {
    gpu::State state;
    gpu::Assembled draw;
    draw.regs = (1u << 0) | (1u << 3) | (1u << 9);
    draw.buffer_count = 2;
    draw.elements[0] = {2, 0, 0};
    draw.elements[3] = {2, 0, 16};
    draw.elements[9] = {2, 1, 0};
    draw.buffers[0].stride = 48;
    draw.buffers[1].stride = 16;

    auto key = [&](const gpu::Assembled& input) {
        gpu::PsoKey k;
        gpu::BuildPsoKey(state, input, 11, 22, nullptr, nullptr, k);
        return k;
    };
    auto same = [](const gpu::PsoKey& a, const gpu::PsoKey& b) {
        return std::memcmp(&a, &b, sizeof(a)) == 0;
    };
    const gpu::PsoKey original = key(draw);
    if (!same(original, key(draw))) return 1;
    draw.buffers[0].stride = 64;
    if (same(original, key(draw))) return 2;
    draw.buffers[0].stride = 48;
    draw.buffers[1].stride = 32;
    if (same(original, key(draw))) return 3;
    draw.buffers[1].stride = 16;
    draw.buffers[2].stride = 999;  // unused bindings must not split the cache
    if (!same(original, key(draw))) return 4;
    std::puts("Vulkan PSO key distinguishes active binding strides");
    return 0;
}
