#pragma once
#include "sandbox/GraphicsPipeline.hpp"
#include <cstddef>

namespace vsb {
struct ResourceUse {
    ImageResource* image = nullptr;
    GpuBuffer* buffer = nullptr;
    bool alternate = false;
    std::uint32_t binding = 0;
    const TextureAsset* texture = nullptr;
    VkDescriptorType descriptor = VK_DESCRIPTOR_TYPE_MAX_ENUM;
    VkSampler sampler = VK_NULL_HANDLE;
    std::string resource;
    unsigned stages = 0;
};

struct Camera2D;
class SceneGpu;
class Render2DPass;

struct PassGlobals {
    std::array<std::uint32_t, 2> resolution;
    float time;
    float delta_time;
    std::uint32_t frame;
    std::uint32_t object_index = 0;
    std::uint32_t padding[2]{};
};
static_assert(sizeof(PassGlobals) == 32 && offsetof(PassGlobals, object_index) == 20);

struct PassShaders {
    const ShaderBinary& first;
    const ShaderBinary* fragment = nullptr;
    const ShaderBinary* skyVertex = nullptr;
    const ShaderBinary* skyFragment = nullptr;
};

class ExperimentPass {
public:
    ExperimentPass(const VulkanContext& gpu, VkDescriptorPool pool, const Manifest& manifest,
        const PassSpec& spec, PassShaders shaders, ShaderLayout layout, GpuResources& resources,
        VkExtent2D scene, const GpuMesh* mesh, const SceneGpu* sceneGpu, SceneDocument* document);
    ~ExperimentPass();

    void record(VkCommandBuffer commands, const Camera& camera, const Camera2D& view2D, float time, float delta, std::uint32_t frame, bool replay = false);
    std::function<void(bool)> surfaceTiming;
    void recordSurface(VkCommandBuffer commands, const std::string& selection = {});
    void preserve(const ExperimentPass& previous);
    void replaceTexture(const TextureAsset& before, const TextureAsset& after);
    std::byte* paramData(const ParamMember& member) { return params_.data + member.offset; }
    const std::byte* paramData(const ParamMember& member) const { return params_.data + member.offset; }
    ParamValue value(const ParamMember& member) const;
    bool set(const ParamMember& member, const ParamValue& value);

    std::string name;
    ShaderLayout layout;
    bool once, training;
    bool writesSimulationState() const { return writesSimulationState_; }
    const std::vector<ResourceUse>& bindings() const { return uses_; }
    bool shadowOnly() const { return colors_.empty(); }
    GpuImage* depthImage() const { return depthAttachment_; }

private:
    struct Uniform {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation memory = nullptr;
        std::byte* data = nullptr;
        VkDeviceSize bytes = 0;
    };
    const VulkanContext& gpu_;
    VkExtent2D extent_{};
    std::array<std::uint32_t, 3> groups_{};
    VkDescriptorSetLayout sceneLayout_{}, surfaceLayout_{};
    VkPipelineLayout surfacePipelineLayout_{};
    VkDescriptorSet surfaceSet_{};
    std::array<VkPipeline, 4> surfacePipelines_{};
    void createSurfaceLayout();
    VkPipeline surfacePipeline(bool inside, bool mask);
    VkDescriptorSet descriptor_ = VK_NULL_HANDLE;
    VkPipelineLayout pipelineLayout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE, skyPipeline_ = VK_NULL_HANDLE, transparentPipeline_ = VK_NULL_HANDLE;
    std::vector<ResourceUse> uses_;
    std::optional<GraphicsSpec> graphics_;
    const GpuMesh* mesh_;
    const SceneGpu* scene_;
    bool writesSimulationState_ = false;
    std::vector<ImageResource*> colors_;
    GpuImage* depthAttachment_ = nullptr;
    GpuImage depth_{};
    Uniform params_;
    Uniform camera_;
    DeletionQueue cleanup_;
    std::unique_ptr<Render2DPass> render2D_;

    void configureDispatch(const Manifest& manifest, const PassSpec& spec, const GpuResources& resources);
    void descriptors(VkDescriptorPool pool, const Manifest& manifest, const PassSpec& spec);
    Uniform uniform(VkDeviceSize bytes);
    void updateDescriptors();
};

std::vector<ResourceUse> bindResources(const Manifest& manifest, const PassSpec& pass,
                                      const ShaderLayout& layout, GpuResources& resources);
void initializeParams(const PassSpec& spec, const Manifest& manifest, const ShaderLayout& layout,
                      std::byte* bytes);
}
