#include "rhi/Frame.hpp"
#include <limits>

namespace vsb {
Frame::Frame(const VulkanContext& gpu, bool presenting) : gpu_(gpu) {
    VkCommandPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool.queueFamilyIndex = gpu.queueFamily;
    VK_CHECK(vkCreateCommandPool(gpu.device, &pool, nullptr, &pool_));
    cleanup_.push([this] { vkDestroyCommandPool(gpu_.device, pool_, nullptr); });

    VkCommandBufferAllocateInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    commands.commandPool = pool_;
    commands.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commands.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(gpu.device, &commands, &commands_));

    VkFenceCreateInfo fence{};
    fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VK_CHECK(vkCreateFence(gpu.device, &fence, nullptr, &fence_));
    cleanup_.push([this] { vkDestroyFence(gpu_.device, fence_, nullptr); });

    if (presenting) {
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VK_CHECK(vkCreateSemaphore(gpu.device, &semaphore, nullptr, &acquired));
        cleanup_.push([this] { vkDestroySemaphore(gpu_.device, acquired, nullptr); });
    }
}

void Frame::wait() const {
    VK_CHECK(vkWaitForFences(gpu_.device, 1, &fence_, VK_TRUE, std::numeric_limits<std::uint64_t>::max()));
}

VkCommandBuffer Frame::begin() const {
    VK_CHECK(vkResetCommandPool(gpu_.device, pool_, 0));
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(commands_, &begin));
    return commands_;
}

void Frame::submit(VkSemaphore finished) const {
    VK_CHECK(vkEndCommandBuffer(commands_));

    VkCommandBufferSubmitInfo commands{};
    commands.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    commands.commandBuffer = commands_;
    VkSemaphoreSubmitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait.semaphore = acquired;
    wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSemaphoreSubmitInfo signal = wait;
    signal.semaphore = finished;

    VkSubmitInfo2 submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commands;
    const bool waitForImage = acquired && finished;
    submit.waitSemaphoreInfoCount = waitForImage ? 1u : 0u;
    submit.pWaitSemaphoreInfos = waitForImage ? &wait : nullptr;
    submit.signalSemaphoreInfoCount = finished ? 1u : 0u;
    submit.pSignalSemaphoreInfos = finished ? &signal : nullptr;

    VK_CHECK(vkResetFences(gpu_.device, 1, &fence_));
    VK_CHECK(vkQueueSubmit2(gpu_.queue, 1, &submit, fence_));
}
}
