#pragma once
#include "sandbox/ExperimentPass.hpp"
#include "scene/SceneSerializer.hpp"

namespace vsb {
class Render2DPass {
public:
    Render2DPass(const VulkanContext& gpu, const Manifest& manifest, const PassSpec& pass, PassShaders shaders,
                 GpuResources& resources, SceneDocument& scene);
    void record(VkCommandBuffer commands, const Camera2D& camera);

private:
    struct Page {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = nullptr;
        void* mapped = nullptr;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        std::map<std::string, VkDescriptorSet> sets;
        DeletionQueue cleanup;
    };
    const VulkanContext& gpu_;
    GpuResources& resources_;
    SceneDocument& scene_;
    ImageResource& target_;
    GraphicsSpec config_;
    VkDescriptorSetLayout descriptors_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    std::uint32_t capacity_ = 0, textures_ = 0;
    DeletionQueue cleanup_;
    std::vector<std::unique_ptr<Page>> pages_;

    std::unique_ptr<Page> allocatePage() const;
    void addPool(Page& page) const;
    VkDescriptorSet descriptor(Page& page, const std::string& texture) const;
};
}
