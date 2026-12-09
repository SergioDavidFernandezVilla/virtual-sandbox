#pragma once
#include "sandbox/GpuResources.hpp"
#include "sandbox/MeshLoader.hpp"
#include "sandbox/ShaderReflection.hpp"

namespace vsb {
VkShaderModule shaderModule(const VulkanContext& gpu, DeletionQueue& cleanup, const ShaderBinary& binary);
VkPipeline graphicsPipeline(const VulkanContext& gpu, VkPipelineLayout layout, const GraphicsSpec& spec,
    const ShaderBinary& vertex, const ShaderBinary& fragment, const ShaderLayout& reflected, VkFormat color);
void drawMesh(VkCommandBuffer commands, GpuImage& color, GpuImage* depth, const GraphicsSpec& spec,
    const GpuMesh& mesh);
}
