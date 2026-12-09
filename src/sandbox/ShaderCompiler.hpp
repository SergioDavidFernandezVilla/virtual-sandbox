#pragma once
#include "sandbox/Manifest.hpp"

namespace vsb {
enum class ShaderStage { compute, vertex, fragment };

struct ShaderBinary {
    std::vector<std::uint32_t> words;
    const char* entry = "main";
    ShaderStage stage = ShaderStage::compute;
    std::filesystem::path source;
};

// One cache per candidate. A reload creates a fresh cache so includes are recompiled.
class ShaderCompiler {
public:
    ShaderCompiler();
    ~ShaderCompiler();
    ShaderCompiler(const ShaderCompiler&) = delete;
    ShaderCompiler& operator=(const ShaderCompiler&) = delete;
    const ShaderBinary& compile(const std::filesystem::path& shader, ShaderStage stage = ShaderStage::compute);

private:
    std::filesystem::path directory_;
    std::map<std::pair<std::filesystem::path, ShaderStage>, ShaderBinary> binaries_;
};
}
