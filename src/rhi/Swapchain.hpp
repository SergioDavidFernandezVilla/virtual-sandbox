#pragma once
#include "rhi/VulkanContext.hpp"
#include <vector>

namespace vsb {
class Swapchain {
public:
    Swapchain(const VulkanContext& gpu, VkExtent2D requested);
    bool ready() const { return handle_ != VK_NULL_HANDLE; }
    VkResult acquire(VkSemaphore available, std::uint32_t& index) const;
    VkResult present(std::uint32_t index) const;

    VkExtent2D extent{};
    VkPresentModeKHR presentMode{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    std::vector<VkImage> images;
    std::vector<VkImageView> views;
    // Reacquiring an image also releases its presentation semaphore for reuse.
    std::vector<VkSemaphore> finished;

private:
    const VulkanContext& gpu_;
    VkQueue presentQueue_ = VK_NULL_HANDLE;
    VkSwapchainKHR handle_ = VK_NULL_HANDLE;
    DeletionQueue cleanup_;
};
}
