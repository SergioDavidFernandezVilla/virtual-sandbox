#pragma once
#include "rhi/ImageUtils.hpp"
#include "sandbox/Manifest.hpp"
#include "sandbox/TextureLoader.hpp"

namespace vsb {
struct ResourceAccess {
    VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_NONE;
    VkAccessFlags2 access = VK_ACCESS_2_NONE;
};

struct GpuImage {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    ResourceAccess last{};
};

struct ImageResource {
    std::array<GpuImage, 2> images{};
    std::uint32_t current = 0;
    bool pingPong = false;
};

struct GpuBuffer {
    VkBuffer handle = VK_NULL_HANDLE;
    VkDeviceSize bytes = 0;
    std::uint32_t count = 0;
    bool zero = false;
    ResourceAccess last{};
    std::uint32_t stride = 0;
    std::string source;
    std::shared_ptr<BinaryBuffer> binary;
    bool initialized = false;
};

GpuImage allocateImage(const VulkanContext& gpu, DeletionQueue& cleanup, VkExtent2D extent,
    VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect, std::uint32_t levels = 1);
void imageBarrier(VkCommandBuffer commands, GpuImage& image, VkImageLayout layout, ResourceAccess next);
void bufferBarrier(VkCommandBuffer commands, GpuBuffer& buffer, ResourceAccess next);

class GpuResources {
public:
    GpuResources(const VulkanContext& gpu, const Manifest& manifest, const DrawImage& draw,
                 TextureCache& cache, const GpuResources* previous, bool force);
    void reset(VkCommandBuffer commands, bool explicitReset);
    GpuImage& finalImage() { return images.at("final").images[0]; }

    std::map<std::string, ImageResource> images;
    std::map<std::string, GpuBuffer> buffers;
    std::map<std::string, std::shared_ptr<TextureAsset>> textures;
private:
    DeletionQueue cleanup_;
};
}
