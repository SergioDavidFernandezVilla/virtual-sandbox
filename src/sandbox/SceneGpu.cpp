#include "sandbox/SceneGpu.hpp"
#include "sandbox/Manifest.hpp"
#include "sandbox/Lighting.hpp"
#include "sandbox/TextureLoader.hpp"
#include <algorithm>
#include <cstring>
#include <limits>

namespace vsb {
namespace {
struct alignas(16) PbrHeader {
    glm::mat4 lightSpace{1};
    glm::vec4 shadow{0, 0, -1, 0};
    glm::vec4 sun{0, 1, 0, 1};
    glm::vec4 post{1};
};
struct alignas(16) PbrFactors {
    glm::vec4 base{1};
    glm::vec4 emissive{0};
    glm::vec4 metallicRoughness{0, 1, 0, 0};
};
static_assert(sizeof(PbrHeader) == 112 && sizeof(PbrFactors) == 48);

void expandBounds(SceneBounds& bounds, const SceneBounds& local, const glm::mat4& model) {
    for (unsigned corner = 0; corner < 8; ++corner) {
        const glm::vec3 point{corner & 1 ? local.max.x : local.min.x,
                              corner & 2 ? local.max.y : local.min.y,
                              corner & 4 ? local.max.z : local.min.z};
        const glm::vec3 world = model * glm::vec4(point, 1);
        bounds.min = glm::min(bounds.min, world);
        bounds.max = glm::max(bounds.max, world);
    }
}
}
SceneGpu::SceneGpu(const VulkanContext& gpu, const Manifest& pipeline, SceneDocument& scene, bool picking)
    : gpu_(gpu), document_(scene), picking_(picking), aliases_(pipeline.meshes) {
    if (pipeline.pbrEnvironment) {
        shadowResolution_ = 2048;
        materialLayout_ = createGltfMaterialLayout(gpu, materialCleanup_);
        materialWhite_ = makeWhiteTexture(gpu, std::make_shared<TextureSampler>(gpu.device, VK_FILTER_NEAREST,
            VK_SAMPLER_ADDRESS_MODE_REPEAT, 1));
    }
    for (const auto& pass : pipeline.passes) {
        if (!materialLayout_ || !pass.graphics || pass.graphics->depthTarget.empty())
            continue;
        const auto& resource = pipeline.resources.at(pass.graphics->depthTarget);
        if (resource.extent)
            shadowResolution_ = (*resource.extent)[0];
        break;
    }
    for (const auto& id : scene.scene.orderedIds()) {
        if (const auto n = scene.scene.entity(id).neural) prepareNeural(n->model);
        if (const auto mesh = scene.scene.entity(id).mesh)
            prepareMesh(mesh->mesh);
    }
}

SceneGpu::~SceneGpu() {
    for (auto& entry : retired_) for (auto& buffer : entry.second) release(buffer);
    release(instances_);
    release(weights_);
    release(pbr_);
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
    const auto geometry = loadMesh(path, materialLayout_ != VK_NULL_HANDLE);
    SceneBounds bounds{glm::vec3{std::numeric_limits<float>::max()},
                       glm::vec3{std::numeric_limits<float>::lowest()}};
    for (const auto& vertex : geometry.vertices) {
        bounds.min = glm::min(bounds.min, vertex.position);
        bounds.max = glm::max(bounds.max, vertex.position);
    }
    auto mesh = std::make_unique<GpuMesh>(gpu_, geometry);
    if (materialLayout_)
        materials_.emplace(name, std::make_unique<MaterialBindings>(gpu_, materialLayout_, geometry, materialWhite_));
    if (picking_) {
        auto& shape = pickMeshes_[name];
        shape.indices = geometry.indices;
        shape.positions.reserve(geometry.vertices.size());
        for (const auto& vertex : geometry.vertices)
            shape.positions.push_back(vertex.position);
    }
    meshes_.emplace(name, std::move(mesh));
    bounds_.emplace(name, bounds);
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

void SceneGpu::prepareFrame(const CameraUBO& camera, size_t slot) {
    auto& scene = document_.scene;
    scene.update_world_transforms();
    GpuSceneLights frameLights{};
    PbrHeader header;
    std::vector<PbrFactors> factors;
    std::string sunId;
    const float high = std::numeric_limits<float>::max();
    SceneBounds worldBounds{glm::vec3(high), glm::vec3(-high)};
    const auto& render = document_.renderSettings;
    header.post = {render.exposure, render.bloomThreshold, render.bloomKnee, render.bloomIntensity};
    header.sun.w = render.environmentIntensity;
    std::uint32_t count = 0;
    std::vector<GpuSceneObject> frameObjects;
    bool neuralVisible = false;
    draws_.clear();
    pbrDraws_.clear();
    std::uint32_t index = 0;
    for (const auto& id : scene.orderedIds()) {
        const auto entity = scene.entity(id);
        const auto& transform = scene.world(id);
        if (const auto& light = entity.light; light && light->intensity > 0 && count < frameLights.size()) {
            const bool point = light->type == LightComponent::Point;
            const auto position = point ? glm::vec3(transform.world_matrix[3]) :
                glm::normalize(glm::vec3(transform.world_matrix * glm::vec4(0, 0, -1, 0)));
            if (!point && light->castsShadow && (sunId.empty() || id < sunId)) {
                sunId = id;
                header.sun = {-position, render.environmentIntensity};
                header.shadow = {light->shadowBias, light->normalBias, static_cast<float>(count), 0};
            }
            frameLights[count++] = {{position, point ? 1.0f : 0.0f}, {light->color, light->intensity},
                                    {light->range, 0, 0, 0}};
        }
        if (entity.neural && entity.neural->visible) {
            neuralVisible = true;
            expandBounds(worldBounds, {glm::vec3(-1),glm::vec3(1)}, transform.world_matrix);
        }
        if (const auto& mesh = entity.mesh; mesh && mesh->visible) {
            draws_.push_back(meshes_.at(mesh->mesh).get());
            if (shadowResolution_) {
                expandBounds(worldBounds, bounds_.at(mesh->mesh), transform.world_matrix);
                const auto& pbr = mesh->material;
                factors.push_back({pbr.baseColor.value_or(glm::vec4(-1)),
                    glm::vec4(pbr.emissive.value_or(glm::vec3(-1)), 0),
                    {pbr.metallic.value_or(-1), pbr.roughness.value_or(-1), 0, 0}});
                const auto& bindings = *materials_.at(mesh->mesh);
                for (const auto& primitive : bindings.primitives)
                    pbrDraws_.push_back({draws_.back(), &primitive, bindings.descriptor(primitive.material),
                        static_cast<std::uint32_t>(frameObjects.size()), bindings.alpha(primitive.material),
                        glm::vec3(transform.world_matrix * glm::vec4(primitive.center, 1))});
            }
            frameObjects.push_back({transform.world_matrix, transform.inv_world_matrix, mesh->base_color,
                                    {index, 0, glm::determinant(glm::mat3(transform.world_matrix)) < 0 ? 1u : 0u, 0}});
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
    if (shadowResolution_) {
        if (!sunId.empty() && (!draws_.empty() || neuralVisible))
            header.lightSpace = directionalLightSpace(glm::vec3(header.sun), worldBounds, shadowResolution_);
        prepareSurfaces(camera, slot, header.lightSpace, sunId.empty() ? glm::vec4(0) : header.sun, count);
        pbrBytes_ = sizeof(header) + factors.size() * sizeof(PbrFactors);
        if (pbrBytes_ > pbr_.bytes) {
            auto next = allocate(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, pbrBytes_);
            release(pbr_);
            pbr_ = next;
        }
        std::memcpy(pbr_.mapped, &header, sizeof(header));
        if (!factors.empty())
            std::memcpy(static_cast<std::byte*>(pbr_.mapped) + sizeof(header), factors.data(),
                        factors.size() * sizeof(PbrFactors));
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, pbr_.allocation, 0, pbrBytes_));
    }
    settings_ = render;
    revision_ = scene.revision();
}

VkDescriptorBufferInfo SceneGpu::objects() const { return {objects_.handle, 0, objectBytes_}; }
VkDescriptorBufferInfo SceneGpu::pbr() const { return {pbr_.handle, 0, pbrBytes_}; }
VkDescriptorBufferInfo SceneGpu::lights() const { return {lights_.handle, 0, lights_.bytes}; }
}
