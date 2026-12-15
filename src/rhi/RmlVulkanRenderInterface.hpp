#pragma once

#include "editor/RmlUiBridge.hpp"
#include "editor/Gizmo.hpp"
#include "rhi/Frame.hpp"
#include "sandbox/GpuResources.hpp"
#include "rhi/Thumbnails.hpp"
#include <map>
#include <optional>

namespace vsb {
class RmlVulkanRenderInterface final : public rml::RenderHost {
public:
    explicit RmlVulkanRenderInterface(const VulkanContext& gpu);
    Thumbnails& thumbnails() { return *thumbnails_; }
    auto counts() const { return std::array{textures_.size(), geometries_.size(), borrowed_}; }
    void configure(VkFormat format);
    void begin(std::size_t slot);
    void bindViewport(const GpuImage& image, bool final, bool premultiplied, bool signedField, bool depth);
    GpuImage& prepareOverlay(const GpuImage&);
    const GpuImage& compose(VkCommandBuffer, const GpuImage&, class Experiment&, const Guides&);
    void releaseViewport();
    void render(VkCommandBuffer commands, VkImageView target, VkExtent2D extent);

private:
    struct Geometry {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceSize indexOffset = 0;
        std::uint32_t count = 0;
        unsigned slots = 0;
        bool released = false;
        DeletionQueue cleanup;
    };
    struct Texture {
        GpuImage image;
        VkDescriptorSet descriptor = VK_NULL_HANDLE;
        VkBuffer staging = VK_NULL_HANDLE;
        unsigned stagingSlot = 0, slots = 0;
        bool released = false;
        DeletionQueue cleanup, stagingCleanup;
    };
    struct Draw {
        Geometry* geometry;
        Texture* texture;
        rml::Point translation;
        std::optional<rml::Rect> scissor;
    };
    VkBuffer uploadBuffer(VkBufferUsageFlags usage, std::span<const std::byte> bytes, DeletionQueue& cleanup);
    VkDescriptorSet imageDescriptor(const GpuImage& image, VkSampler sampler, DeletionQueue& cleanup);
    void upload(VkCommandBuffer commands, Texture& texture);
    rml::Handle compile(std::span<const rml::Vertex> vertices, std::span<const int> indices) override;
    void releaseGeometry(rml::Handle handle) override;
    void draw(rml::Handle geometry, rml::Handle texture, rml::Point translation, const rml::Rect* scissor) override;
    rml::Handle generate(std::span<const std::uint8_t> rgba, rml::Size size) override;
    rml::Handle load(std::string_view path, rml::Size& size) override;
    void releaseTexture(rml::Handle handle) override;

    const VulkanContext& gpu_;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    VkDescriptorSetLayout setLayout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkSampler linear_ = VK_NULL_HANDLE, nearest_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    DeletionQueue cleanup_, pipelineCleanup_, viewportCleanup_;
    std::array<VkDescriptorSet, MAX_FRAMES_IN_FLIGHT> viewport_{};
    std::size_t slot_ = 0;
    unsigned slotBit_ = 0, viewportMode_ = 0;
    rml::Handle next_ = 1, white_ = 0;
    std::map<rml::Handle, Geometry> geometries_;
    std::map<rml::Handle, Texture> textures_;
    std::vector<Draw> draws_;
    std::size_t borrowed_{};
    struct OverlaySlot {
        DeletionQueue resources;
        GpuImage color, mask;
        VkDescriptorSet source{}, silhouette{};
        VkBuffer buffer{};
        VmaAllocation memory{};
        void* mapped{};
    };
    struct OverlayPipelines {
        VkPipeline copy{}, grid{}, mask{}, outline{}, handles{};
    };
    OverlayPipelines& overlayPipelines(bool depth);
    VkPipelineLayout overlayLayout_{};
    std::array<OverlayPipelines, 2> pipelines_{};
    std::array<OverlaySlot, MAX_FRAMES_IN_FLIGHT> overlays_{};
    // Destroy first so entry cleanup can still release descriptors and unregister handles.
    std::unique_ptr<Thumbnails> thumbnails_;
};
}
