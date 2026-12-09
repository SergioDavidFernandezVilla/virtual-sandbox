#pragma once
#include "rhi/VulkanContext.hpp"

namespace vsb {
inline constexpr std::size_t MAX_FRAMES_IN_FLIGHT = 2;

class Frame {
public:
    Frame(const VulkanContext& gpu, bool presenting);
    void wait() const;
    VkCommandBuffer begin() const;
    void submit(VkSemaphore finished = VK_NULL_HANDLE) const;

    VkSemaphore acquired = VK_NULL_HANDLE;

private:
    const VulkanContext& gpu_;
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer commands_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    DeletionQueue cleanup_;
};
}
