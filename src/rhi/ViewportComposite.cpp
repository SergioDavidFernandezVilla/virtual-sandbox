#include "rhi/ViewportComposite.hpp"
#include "sandbox/GraphicsPipeline.hpp"
#include <imgui.h>

namespace vsb {
VkPipeline createViewportComposite(const VulkanContext& gpu, VkFormat format, DeletionQueue& cleanup, const char* shader) {
    ShaderCompiler compiler;
    const auto root = shaderPathFromUtf8(VSB_VIEWPORT_SHADER_DIR);
    const auto& vertex = compiler.compile(root / "viewport_composite.vert", ShaderStage::vertex);
    const auto& fragment = compiler.compile(root / shader, ShaderStage::fragment);
    // Match the pinned ImGui Vulkan backend's descriptors, push constants and ImDrawVert ABI.
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                         VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo descriptors{};
    descriptors.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    descriptors.bindingCount = 1;
    descriptors.pBindings = &binding;
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu.device, &descriptors, nullptr, &set));
    DeletionQueue temporary;
    temporary.push([device = gpu.device, set] { vkDestroyDescriptorSetLayout(device, set, nullptr); });
    constexpr VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT, 0, 4 * sizeof(float)};
    VkPipelineLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.setLayoutCount = 1;
    info.pSetLayouts = &set;
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &push;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreatePipelineLayout(gpu.device, &info, nullptr, &layout));
    temporary.push([device = gpu.device, layout] { vkDestroyPipelineLayout(device, layout, nullptr); });
    constexpr VkVertexInputBindingDescription vertices{0, sizeof(ImDrawVert), VK_VERTEX_INPUT_RATE_VERTEX};
    constexpr VkVertexInputAttributeDescription attributes[]{
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, pos)},
        {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(ImDrawVert, uv)},
        {2, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(ImDrawVert, col)}};
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &vertices;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    GraphicsSpec spec;
    spec.depth = false;
    spec.cull = CullMode::none;
    const auto pipeline = graphicsPipeline(gpu, layout, spec, vertex, fragment, {}, {&format, 1}, true, &input);
    cleanup.push([device = gpu.device, pipeline] { vkDestroyPipeline(device, pipeline, nullptr); });
    return pipeline;
}
}
