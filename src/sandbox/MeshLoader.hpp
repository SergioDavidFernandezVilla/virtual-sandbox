#pragma once
#include "rhi/VulkanContext.hpp"
#include <filesystem>
#include <glm/vec3.hpp>
#include <vector>

namespace vsb {
struct Vertex {
    glm::vec3 position;
    float u = 0;
    glm::vec3 normal{0, 1, 0};
    float v = 0;
};
static_assert(sizeof(Vertex) == 32 && offsetof(Vertex, normal) == 16);

struct MeshGeometry {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

MeshGeometry loadMesh(const std::filesystem::path& path);

class GpuMesh {
public:
    GpuMesh(const VulkanContext& gpu, const MeshGeometry& source);
    void draw(VkCommandBuffer commands) const;
private:
    VkBuffer vertices_ = VK_NULL_HANDLE;
    VkBuffer indices_ = VK_NULL_HANDLE;
    std::uint32_t indexCount_ = 0;
    DeletionQueue cleanup_;
};
}
