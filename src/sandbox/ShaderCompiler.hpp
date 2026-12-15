#pragma once
#include "sandbox/Manifest.hpp"
#include "sandbox/ShaderDependencies.hpp"
#include <memory>

namespace vsb {
struct ShaderBinary {
    std::vector<std::uint32_t> words;
    const char* entry = "main";
    ShaderStage stage = ShaderStage::compute;
    std::filesystem::path source;
    ShaderPaths dependencies;
    std::string warnings;
};

struct CompiledShaders {
    std::map<ShaderKey, std::shared_ptr<const ShaderBinary>> binaries;
    ShaderDependents dependents;
};

class ShaderCompiler {
public:
    ShaderCompiler(const CompiledShaders* previous = nullptr, const ShaderPaths& changed = {}, Telemetry* telemetry = nullptr);
    ~ShaderCompiler();
    bool surfaceHalf = false, surfaceMask = false;
    ShaderCompiler(const ShaderCompiler&) = delete;
    ShaderCompiler& operator=(const ShaderCompiler&) = delete;
    const ShaderBinary& compile(const std::filesystem::path& shader, ShaderStage stage = ShaderStage::compute);
    const ShaderPaths& discoveredPaths() const { return discovered_; }
    CompiledShaders takeCompiled() { return std::move(compiled_); }

private:
    std::filesystem::path directory_;
    const CompiledShaders* previous_;
    Telemetry* telemetry_;
    std::set<ShaderKey> dirty_;
    ShaderPaths discovered_;
    CompiledShaders compiled_;
    const ShaderBinary& remember(const ShaderKey& key, std::shared_ptr<const ShaderBinary> binary);
};
}
