#pragma once
#include "sandbox/GpuResources.hpp"
#include "sandbox/MeshLoader.hpp"
#include "sandbox/ShaderReflection.hpp"
#include <span>

namespace vsb {
VkShaderModule shaderModule(const VulkanContext& gpu, DeletionQueue& cleanup, const ShaderBinary& binary);
VkPipeline graphicsPipeline(const VulkanContext& gpu, VkPipelineLayout layout, const GraphicsSpec& spec,
    const ShaderBinary& vertex, const ShaderBinary& fragment, const ShaderLayout& reflected,
    std::span<const VkFormat> colors, bool premultiplied = false,
    const VkPipelineVertexInputStateCreateInfo* customInput = nullptr, bool readOnlyDepth = false);
void beginGraphics(VkCommandBuffer commands, std::span<ImageResource* const> colors, GpuImage* depth,
                   const GraphicsSpec& spec, VkExtent2D extent, bool resume = false, GpuImage* mask = nullptr);
}
