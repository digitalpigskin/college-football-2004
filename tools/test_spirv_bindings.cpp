// Regression for the actual glslang fallback's descriptor layout. Run with:
// clang++ -std=c++20 -ffunction-sections -fdata-sections -Isdk/runtime \
//   tools/test_spirv_bindings.cpp sdk/runtime/gpu/spirv.cpp sdk/runtime/gpu/shaders.cpp \
//   -Wl,--gc-sections -lglslang -lSPIRV -lglslang-default-resource-limits -ldl -lpthread \
//   -o local/test_spirv_bindings && local/test_spirv_bindings
#include "gpu/spirv.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

int main() {
    const char* source = R"(
cbuffer VC : register(b0) { float4 v; };
cbuffer DC : register(b1) { float4 d; };
Texture2D tex0 : register(t0), tex1 : register(t1), tex2 : register(t2), tex3 : register(t3);
SamplerState smp0 : register(s0), smp1 : register(s1), smp2 : register(s2), smp3 : register(s3);
float4 main(float2 uv : TEXCOORD0) : SV_Target {
    return v + d + tex0.Sample(smp0, uv) + tex1.Sample(smp1, uv)
                 + tex2.Sample(smp2, uv) + tex3.Sample(smp3, uv);
})";
    std::vector<uint32_t> words;
    std::string error;
    if (!gpu::CompileHlslToSpirv(source, "main", true, words, &error)) {
        std::fprintf(stderr, "shader compilation failed: %s\n", error.c_str());
        return 1;
    }
    std::unordered_map<uint32_t, std::string> names;
    std::unordered_map<uint32_t, uint32_t> bindings, sets;
    for (size_t i = 5; i < words.size();) {
        uint32_t count = words[i] >> 16, opcode = words[i] & 0xffff;
        if (!count || i + count > words.size()) return 2;
        if (opcode == 5 && count >= 3) {  // OpName
            const char* p = reinterpret_cast<const char*>(&words[i + 2]);
            size_t n = (count - 2) * sizeof(uint32_t);
            const char* end = static_cast<const char*>(std::memchr(p, 0, n));
            if (!end) return 2;
            names[words[i + 1]] = std::string(p, end);
        } else if (opcode == 71 && count >= 4) {  // OpDecorate
            if (words[i + 2] == 33) bindings[words[i + 1]] = words[i + 3];
            if (words[i + 2] == 34) sets[words[i + 1]] = words[i + 3];
        }
        i += count;
    }
    const char* wanted[] = {"tex0", "tex1", "tex2", "tex3", "smp0", "smp1", "smp2", "smp3"};
    for (uint32_t i = 0; i < 8; i++) {
        bool found = false;
        for (const auto& [id, name] : names) if (name == wanted[i]) {
            found = bindings.count(id) && sets.count(id) && bindings[id] == i + 2 && sets[id] == 0;
            if (!found) std::fprintf(stderr, "%s: binding %u set %u, expected %u set 0\n", wanted[i],
                                     bindings.count(id) ? bindings[id] : ~0u, sets.count(id) ? sets[id] : ~0u, i + 2);
        }
        if (!found) return 3;
    }
    std::puts("SPIR-V texture and sampler bindings match the Vulkan layout");
    return 0;
}
