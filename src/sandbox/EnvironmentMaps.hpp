#pragma once
#include "sandbox/TextureLoader.hpp"
#include <glm/vec3.hpp>

namespace vsb {
class ShaderCompiler;
struct EnvironmentKey {
    std::optional<AssetFile> hdr;
    glm::vec3 toSun{0, 1, 0};
    bool operator==(const EnvironmentKey&) const = default;
};

class EnvironmentMaps {
public:
    static EnvironmentKey key(SceneDocument& scene);
    EnvironmentMaps(const VulkanContext& gpu, TextureCache& cache, ShaderCompiler& compiler, EnvironmentKey source);
    EnvironmentKey source;
    std::array<std::shared_ptr<TextureAsset>, environmentBindings.size()> maps;
};
}
