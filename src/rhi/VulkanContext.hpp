#pragma once
#include "core/DeletionQueue.hpp"
#include "core/Types.hpp"
#include "core/TelemetryStats.hpp"
#include <vk_mem_alloc.h>

struct SDL_Window;

namespace vsb {
struct Report;
struct VulkanContext {
    VulkanContext(SDL_Window* window, Report& report);
    ~VulkanContext();
    MemoryBudget memoryBudget() const;

    VkPhysicalDeviceProperties adapterProperties{};
    bool surfaceHalf = false;
    bool cooperativeMatrix = false;
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    std::uint32_t queueFamily = 0;
    std::uint32_t presentFamily = 0;
    VmaAllocator allocator = nullptr;

private:
    bool memoryBudgetSupported_ = false;
    DeletionQueue cleanup_;
};
}
