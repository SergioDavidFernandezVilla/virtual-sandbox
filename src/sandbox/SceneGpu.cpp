#include "sandbox/SceneGpu.hpp"
#include "sandbox/Manifest.hpp"
#include <algorithm>
#include <cstring>
#include <limits>

namespace vsb {
SceneGpu::SceneGpu(const VulkanContext& gpu, const Manifest& pipeline, SceneDocument& scene)
    : gpu_(gpu), document_(scene), aliases_(pipeline.meshes) {
    for (const auto& id : scene.scene.orderedIds()) {
        if (const auto mesh = scene.scene.entity(id).mesh)
            prepareMesh(mesh->mesh);
    }
}

SceneGpu::~SceneGpu() {
    release(lights_);
    release(objects_);
}

std::filesystem::path SceneGpu::meshPath(const std::string& name) const {
    if (const auto alias = aliases_.find(name); alias != aliases_.end())
        return alias->second;
    const auto path = shaderPathFromUtf8(name);
    if (!isMeshPath(name) || path.has_root_path())
        throw std::invalid_argument("Unknown mesh '" + name + "'. Use a mesh alias or relative .gltf/.glb path");
    return (document_.source.parent_path() / path).lexically_normal();
}

void SceneGpu::prepareMesh(const std::string& name) {
    if (meshes_.contains(name))
        return;
    const auto path = meshPath(name);
    const auto geometry = loadMesh(path);
    SceneBounds bounds{glm::vec3{std::numeric_limits<float>::max()},
                       glm::vec3{std::numeric_limits<float>::lowest()}};
    for (const auto& vertex : geometry.vertices) {
        bounds.min = glm::min(bounds.min, vertex.position);
        bounds.max = glm::max(bounds.max, vertex.position);
    }
    meshes_.emplace(name, std::make_unique<GpuMesh>(gpu_, geometry));
    document_.scene.setBounds(name, bounds);
}

SceneGpu::Buffer SceneGpu::allocate(VkBufferUsageFlags usage, VkDeviceSize bytes) {
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = bytes;
    buffer.usage = usage;
    VmaAllocationCreateInfo allocation{};
    allocation.usage = VMA_MEMORY_USAGE_AUTO;
    allocation.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    Buffer result;
    result.bytes = bytes;
    VmaAllocationInfo info{};
    VK_CHECK(vmaCreateBuffer(gpu_.allocator, &buffer, &allocation, &result.handle, &result.allocation, &info));
    result.mapped = info.pMappedData;
    return result;
}

void SceneGpu::release(Buffer& buffer) {
    if (buffer.handle)
        vmaDestroyBuffer(gpu_.allocator, buffer.handle, buffer.allocation);
    buffer = {};
}

void SceneGpu::upload(Buffer& buffer, const void* data, VkDeviceSize bytes) {
    std::memcpy(buffer.mapped, data, static_cast<std::size_t>(bytes));
    VK_CHECK(vmaFlushAllocation(gpu_.allocator, buffer.allocation, 0, bytes));
}

void SceneGpu::prepareFrame() {
    auto& scene = document_.scene;
    scene.update_world_transforms();
    GpuSceneLights frameLights{};
    std::uint32_t count = 0;
    std::vector<GpuSceneObject> frameObjects;
    draws_.clear();
    std::uint32_t index = 0;
    for (const auto& id : scene.orderedIds()) {
        const auto entity = scene.entity(id);
        const auto& transform = scene.world(id);
        if (const auto& light = entity.light; light && light->intensity > 0 && count < frameLights.size()) {
            const bool point = light->type == LightComponent::Point;
            const auto position = point ? glm::vec3(transform.world_matrix[3]) :
                glm::normalize(glm::vec3(transform.world_matrix * glm::vec4(0, 0, -1, 0)));
            frameLights[count++] = {{position, point ? 1.0f : 0.0f}, {light->color, light->intensity},
                                    {light->range, 0, 0, 0}};
        }
        if (const auto& mesh = entity.mesh; mesh && mesh->visible) {
            draws_.push_back(meshes_.at(mesh->mesh).get());
            frameObjects.push_back({transform.world_matrix, transform.inv_world_matrix, mesh->base_color,
                                    {index, 0, 0, 0}});
        }
        ++index;
    }
    if (frameObjects.empty())
        frameObjects.emplace_back();
    for (auto& object : frameObjects)
        object.meta.y = count;

    objectBytes_ = frameObjects.size() * sizeof(GpuSceneObject);
    if (objectBytes_ > objects_.bytes) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(gpu_.physical, &properties);
        const VkDeviceSize limit = properties.limits.maxStorageBufferRange;
        if (objectBytes_ > limit)
            throw std::runtime_error("SceneObjects exceeds maxStorageBufferRange");
        auto next = allocate(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                             std::min(limit, std::max(objectBytes_, 2 * objects_.bytes)));
        release(objects_);
        objects_ = next;
    }
    if (!lights_.handle)
        lights_ = allocate(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, sizeof(frameLights));
    upload(objects_, frameObjects.data(), objectBytes_);
    upload(lights_, frameLights.data(), sizeof(frameLights));
    revision_ = scene.revision();
}

VkDescriptorBufferInfo SceneGpu::objects() const { return {objects_.handle, 0, objectBytes_}; }
VkDescriptorBufferInfo SceneGpu::lights() const { return {lights_.handle, 0, lights_.bytes}; }
}
