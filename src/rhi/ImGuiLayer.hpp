#pragma once
#include "rhi/Frame.hpp"
#include <array>
#include "rhi/Thumbnails.hpp"
#include "rhi/VulkanContext.hpp"

union SDL_Event;
struct ImVec2;

namespace vsb {
struct GpuImage;
class ImGuiLayer {
public:
    ImGuiLayer(SDL_Window* window, const VulkanContext& gpu);
    ~ImGuiLayer();
    void configure(VkFormat format, std::uint32_t imageCount);
    void process(const SDL_Event& event);
    void begin();
    std::unique_ptr<Thumbnails> thumbnails;
    std::uint64_t viewportTexture(std::size_t slot, VkImageView view);
    static void drawViewportImage(std::uint64_t texture, ImVec2 size);
    void bindViewport(std::size_t slot, const GpuImage& image, bool final, bool premultiplied, bool orthographicDepth, bool signedField);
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
    VkSampler nearest_ = VK_NULL_HANDLE;
    std::array<VkDescriptorSet, MAX_FRAMES_IN_FLIGHT> viewports_{};
    std::array<VkPipeline, 7> composites_{};
    VkPipeline activeComposite_ = VK_NULL_HANDLE;
    DeletionQueue viewportPipelineCleanup_;
    DeletionQueue cleanup_;
};
}
