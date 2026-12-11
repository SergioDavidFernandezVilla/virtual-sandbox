#pragma once
#include "rhi/VulkanContext.hpp"

union SDL_Event;

namespace vsb {
class ImGuiLayer {
public:
    ImGuiLayer(SDL_Window* window, const VulkanContext& gpu);
    ~ImGuiLayer();
    void configure(VkFormat format, std::uint32_t imageCount);
    void process(const SDL_Event& event);
    void begin();
    std::uint64_t viewportTexture(VkImageView view);
    void releaseViewport();
    void render(VkCommandBuffer commands, VkImageView target, VkExtent2D extent);

private:
    void refreshScale();

    const VulkanContext& gpu_;
    SDL_Window* window_;
    float uiScale_ = 0.0f;
    float pixelDensity_ = 0.0f;
    bool scaleDirty_ = true;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    std::uint32_t imageCount_ = 0;
    bool vulkanReady_ = false;
    VkSampler sampler_ = VK_NULL_HANDLE;
    VkDescriptorSet viewport_ = VK_NULL_HANDLE;
    DeletionQueue cleanup_;
};
}
