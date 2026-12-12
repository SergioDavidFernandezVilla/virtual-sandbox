#pragma once
#include "sandbox/ShaderCompiler.hpp"
#include <volk.h>

namespace vsb {
enum class ParamKind { floating, integer, unsignedInteger, boolean, vec2, vec3, vec4 };

struct ParamMember {
    std::string name;
    ParamKind kind;
    std::uint32_t offset;
    std::uint32_t size;
    bool operator==(const ParamMember&) const = default;
};

struct ResourceBinding {
    std::string name;
    std::uint32_t binding;
    VkFormat format;
    VkDescriptorType type;
    VkShaderStageFlags stages;
    bool cube = false;
};

struct UniformBinding {
    std::uint32_t binding;
    VkShaderStageFlags stages;
};

struct ShaderLayout {
    std::array<std::uint32_t, 3> local{};
    std::vector<VkVertexInputAttributeDescription> vertexInputs;
    std::vector<ResourceBinding> resources;
    std::optional<UniformBinding> paramBinding;
    std::optional<UniformBinding> cameraBinding;
    std::optional<UniformBinding> sceneObjectsBinding, sceneLightsBinding, scenePbrBinding;
    unsigned materialBindings = 0;
    std::uint32_t paramBytes = 0;
    std::vector<ParamMember> members;
    std::uint32_t pushBytes = 0;
    VkShaderStageFlags pushStages = 0;
};

ShaderLayout reflectShader(const ShaderBinary& shader, const PassSpec& pass);
ShaderLayout mergeLayouts(ShaderLayout vertex, const ShaderLayout& fragment, const PassSpec& pass);
}
