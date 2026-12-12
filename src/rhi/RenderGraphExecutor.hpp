#pragma once
#include "rhi/VulkanContext.hpp"
#include "sandbox/RenderGraph.hpp"

namespace vsb {
struct GpuImage;
class GpuResources;

class RenderGraphExecutor {
public:
    void apply(VkCommandBuffer commands, std::span<const rg::Barrier> barriers, GpuResources& resources) const;
    std::map<std::string, GpuImage*> depth;
};
unsigned renderGraphStages(VkShaderStageFlags stages);
}
