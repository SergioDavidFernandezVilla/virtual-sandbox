#pragma once
#include "sandbox/MeshLoader.hpp"
#include "sandbox/MaterialBindings.hpp"
#include "scene/SceneSerializer.hpp"
#include <map>
#include "sandbox/NeuralSurface.hpp"

namespace vsb {
struct GpuImage;
struct alignas(16) GpuSceneObject {
    glm::mat4 model{1};
    glm::mat4 inv_model{1};
    glm::vec4 base_color{1};
    glm::uvec4 meta{0};
};
static_assert(sizeof(GpuSceneObject) == 160 && offsetof(GpuSceneObject, meta) == 144);

struct alignas(16) GpuSceneLight {
    glm::vec4 position_type{0};
    glm::vec4 color_intensity{0};
    glm::vec4 range{0};
};
using GpuSceneLights = std::array<GpuSceneLight, 8>;
static_assert(sizeof(GpuSceneLights) == 384);

struct Manifest;
struct PbrDraw {
    const GpuMesh* mesh;
    const MeshPrimitive* primitive;
    VkDescriptorSet material;
    std::uint32_t object;
    MeshAlphaMode alpha;
    glm::vec3 center;
};
struct SurfaceDraw {
    std::string id;
    bool shadow, inside, mirrored;
    unsigned weightOffset;
};
struct SurfaceData {
    glm::mat4 model, inverse, vp, light;
    glm::vec4 eye, sun, base, emission, factors, trace;
    glm::uvec4 meta;
};
static_assert(sizeof(SurfaceData) == 368);
class SceneGpu {
public:
    static bool hasSurfaces(const SceneDocument* doc) {
        if (doc) for (const auto& id : doc->scene.orderedIds())
            if (doc->scene.entity(id).neural) return true;
        return false;
    }
    SceneGpu(const VulkanContext& gpu, const Manifest& pipeline, SceneDocument& scene, bool picking = false);
    ~SceneGpu();
    const PickMeshes& pickMeshes() const { return pickMeshes_; }
    void prepareMesh(const std::string& name);
    void prepareNeural(const std::string& name);
    const NeuralSurface& surface(const std::string& name) const { return *surfaces_.at(name); }
    void prepareFrame(const CameraUBO& camera, size_t slot);
    static constexpr unsigned uniformBytes = 4048;
    GpuImage* selectionMask = nullptr;
    std::string selectedSurface;
    std::vector<SurfaceDraw> surfaces;
    std::array<VkDescriptorBufferInfo,2> surfaceBuffers() const;
    const GpuMesh& mesh(const std::string& name) const { return *meshes_.at(name); }
    std::filesystem::path meshPath(const std::string& name) const;
    const std::vector<const GpuMesh*>& draws() const { return draws_; }
    VkDescriptorBufferInfo objects() const;
    VkDescriptorBufferInfo lights() const;
    VkDescriptorBufferInfo pbr() const;
    VkDescriptorSetLayout materialLayout() const { return materialLayout_; }
    const std::vector<PbrDraw>& pbrDraws() const { return pbrDraws_; }
    bool needsFrame() const { return revision_ != document_.scene.revision() || settings_ != document_.renderSettings; }
    SceneDocument& document() const { return document_; }

private:
    struct Buffer {
        VkBuffer handle = VK_NULL_HANDLE;
        VmaAllocation allocation = nullptr;
        void* mapped = nullptr;
        VkDeviceSize bytes = 0;
    };
    Buffer allocate(VkBufferUsageFlags usage, VkDeviceSize bytes);
    void release(Buffer& buffer);
    void upload(Buffer& buffer, const void* data, VkDeviceSize bytes);
    PickSurfaces surfaces_;
    SurfaceCache models_;
    Buffer instances_, weights_;
    std::map<size_t, std::vector<Buffer>> retired_;
    std::vector<const NeuralSurface*> uploaded_;
    void prepareSurfaces(const CameraUBO&, size_t, const glm::mat4&, glm::vec4, unsigned);
    const VulkanContext& gpu_;
    SceneDocument& document_;
    bool picking_;
    PickMeshes pickMeshes_;
    std::map<std::string, std::filesystem::path> aliases_;
    DeletionQueue materialCleanup_;
    VkDescriptorSetLayout materialLayout_ = VK_NULL_HANDLE;
    std::shared_ptr<TextureAsset> materialWhite_;
    std::map<std::string, std::unique_ptr<MaterialBindings>> materials_;
    std::map<std::string, std::unique_ptr<GpuMesh>> meshes_;
    std::vector<PbrDraw> pbrDraws_;
    std::vector<const GpuMesh*> draws_;
    std::map<std::string, SceneBounds> bounds_;
    std::uint32_t shadowResolution_ = 0;
    RenderSettings settings_;
    Buffer objects_, lights_, pbr_;
    VkDeviceSize pbrBytes_ = 0;
    VkDeviceSize objectBytes_ = sizeof(GpuSceneObject);
    std::size_t revision_ = 0;
};
}
