#pragma once
#include "rhi/VulkanContext.hpp"
#include <filesystem>

namespace vsb {
inline constexpr VkFormat drawFormat = VK_FORMAT_R8G8B8A8_UNORM;

struct DrawImage {
    DrawImage(const VulkanContext& gpu, VkExtent2D extent);
    void clear(VkCommandBuffer commands, std::uint64_t frame);
    VkImageView view() const { return view_; }

    VkExtent2D extent;
    VkImage image = VK_NULL_HANDLE;

private:
    VkImageView view_ = VK_NULL_HANDLE;
    VkImageLayout layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
    DeletionQueue cleanup_;
};

struct Readback {
    Readback(VmaAllocator allocator, VkExtent2D extent);
    void copy(VkCommandBuffer commands, VkImage source) const;
    void save(const std::filesystem::path& path) const;

private:
    VmaAllocator allocator_;
    VkExtent2D extent_;
    VkBuffer buffer_ = VK_NULL_HANDLE;
    VmaAllocation allocation_ = nullptr;
    void* pixels_ = nullptr;
    DeletionQueue cleanup_;
};

void transition(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to);
}
