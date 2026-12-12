#pragma once
#include "rhi/VulkanContext.hpp"
#include <filesystem>
#include <glm/glm.hpp>
#include <array>
#include <optional>
#include <vector>

namespace vsb {
struct Vertex {
    glm::vec3 position;
    float u = 0;
    glm::vec3 normal{0, 1, 0};
    float v = 0;
    std::array<glm::vec2, 5> textureUv{};
    glm::vec4 tangent{0};
    glm::vec4 color{1};
};
static_assert(offsetof(Vertex, normal) == 16 && offsetof(Vertex, textureUv) == 32);

struct MeshTexture {
    std::size_t image = 0, uv = 0;
    VkFilter min = VK_FILTER_LINEAR, mag = VK_FILTER_LINEAR;
    VkSamplerAddressMode wrapS = VK_SAMPLER_ADDRESS_MODE_REPEAT, wrapT = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    VkSamplerMipmapMode mip = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    bool mipmaps = true;
};

enum class MeshAlphaMode { opaque, mask, blend };

struct MeshMaterial {
    glm::vec4 base{1};
    glm::vec3 emissive{0};
    float metallic = 1, roughness = 1, normalScale = 1, occlusionStrength = 1, alphaCutoff = 0.5f;
    MeshAlphaMode alpha = MeshAlphaMode::opaque;
    bool doubleSided = false;
    std::array<std::optional<MeshTexture>, 5> textures;
};

struct MeshPrimitive {
    std::uint32_t first = 0, count = 0;
    std::size_t material = 0;
    glm::vec3 center{0};
};

struct MeshGeometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<MeshPrimitive> primitives;
    std::vector<MeshMaterial> materials;
    std::vector<std::vector<std::byte>> images;
};

MeshGeometry loadMesh(const std::filesystem::path& path, bool materials = false);

class GpuMesh {
public:
    GpuMesh(const VulkanContext& gpu, const MeshGeometry& source);
    void draw(VkCommandBuffer commands) const;
    void draw(VkCommandBuffer commands, const MeshPrimitive& primitive) const;
private:
    VkBuffer vertices_ = VK_NULL_HANDLE;
    VkBuffer indices_ = VK_NULL_HANDLE;
    std::uint32_t indexCount_ = 0;
    DeletionQueue cleanup_;
};
}
