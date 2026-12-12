#pragma once
#include "rhi/VulkanContext.hpp"

namespace vsb {
VkPipeline createViewportComposite(const VulkanContext& gpu, VkFormat format, DeletionQueue& cleanup, const char* shader);
}
