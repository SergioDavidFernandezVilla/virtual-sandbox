#include "sandbox/GraphicsPipeline.hpp"

namespace vsb {
VkShaderModule shaderModule(const VulkanContext& gpu, DeletionQueue& cleanup, const ShaderBinary& binary) {
    VkShaderModuleCreateInfo moduleInfo{};
    moduleInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    moduleInfo.codeSize = binary.words.size() * sizeof(std::uint32_t);
    moduleInfo.pCode = binary.words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    VK_CHECK(vkCreateShaderModule(gpu.device, &moduleInfo, nullptr, &module));
    cleanup.push([device = gpu.device, module] { vkDestroyShaderModule(device, module, nullptr); });
    return module;
}

VkPipeline graphicsPipeline(const VulkanContext& gpu, VkPipelineLayout layout, const GraphicsSpec& spec,
    const ShaderBinary& vertex, const ShaderBinary& fragment, const ShaderLayout& reflected,
    std::span<const VkFormat> colors, bool premultiplied, const VkPipelineVertexInputStateCreateInfo* customInput, bool readOnlyDepth) {
    DeletionQueue temporary;
    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[0].module = shaderModule(gpu, temporary, vertex);
    stages[1].module = shaderModule(gpu, temporary, fragment);
    stages[0].pName = vertex.entry;
    stages[1].pName = fragment.entry;

    constexpr std::array<VkVertexInputAttributeDescription, 11> supported{{
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
        {2, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, u)},
        {3, 0, VK_FORMAT_R32_SFLOAT, offsetof(Vertex, v)},
        {4, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, textureUv)},
        {5, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, textureUv) + sizeof(glm::vec2)},
        {6, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, textureUv) + 2 * sizeof(glm::vec2)},
        {7, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, textureUv) + 3 * sizeof(glm::vec2)},
        {8, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vertex, textureUv) + 4 * sizeof(glm::vec2)},
        {9, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, tangent)},
        {10, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vertex, color)}
    }};
    std::vector<VkVertexInputAttributeDescription> attributes;
    for (const auto& input : reflected.vertexInputs) {
        if (input.location >= supported.size() || input.format != supported[input.location].format)
            throw ExperimentError({displayPath(vertex.source), 0, "Vertex attributes must follow the Vertex layout"});
        attributes.push_back(supported[input.location]);
    }
    constexpr VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = attributes.empty() ? 0u : 1u;
    input.pVertexBindingDescriptions = attributes.empty() ? nullptr : &binding;
    input.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
    input.pVertexAttributeDescriptions = attributes.data();
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = spec.cull == CullMode::back ? VK_CULL_MODE_BACK_BIT :
                      spec.cull == CullMode::front ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo samples{};
    samples.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depth.depthTestEnable = depth.depthWriteEnable = spec.depth ? VK_TRUE : VK_FALSE;
    depth.depthWriteEnable = spec.depth && !readOnlyDepth && !spec.skybox && !spec.transparent;
    depth.depthCompareOp = spec.skybox ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;

    VkPipelineColorBlendAttachmentState attachment{};
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    if (premultiplied) {
        attachment.blendEnable = VK_TRUE;
        attachment.srcColorBlendFactor = attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
        attachment.dstColorBlendFactor = attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        attachment.colorBlendOp = attachment.alphaBlendOp = VK_BLEND_OP_ADD;
    }
    VkPipelineColorBlendStateCreateInfo blend{};
    blend.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    const std::vector attachments(colors.size(), attachment);
    blend.attachmentCount = static_cast<std::uint32_t>(attachments.size());
    blend.pAttachments = attachments.data();
    constexpr std::array dynamicStates{VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamic.pDynamicStates = dynamicStates.data();

    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = static_cast<std::uint32_t>(colors.size());
    rendering.pColorAttachmentFormats = colors.data();
    rendering.depthAttachmentFormat = (spec.depth || readOnlyDepth) ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_UNDEFINED;
    VkGraphicsPipelineCreateInfo pipeline{};
    pipeline.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipeline.pNext = &rendering;
    pipeline.stageCount = static_cast<std::uint32_t>(stages.size());
    pipeline.pStages = stages.data();
    pipeline.pVertexInputState = customInput ? customInput : &input;
    pipeline.pInputAssemblyState = &assembly;
    pipeline.pViewportState = &viewport;
    pipeline.pRasterizationState = &raster;
    pipeline.pMultisampleState = &samples;
    pipeline.pDepthStencilState = &depth;
    pipeline.pColorBlendState = &blend;
    pipeline.pDynamicState = &dynamic;
    pipeline.layout = layout;
    VkPipeline handle = VK_NULL_HANDLE;
    const auto result = vkCreateGraphicsPipelines(gpu.device, VK_NULL_HANDLE, 1, &pipeline, nullptr, &handle);
    if (result != VK_SUCCESS && handle)
        vkDestroyPipeline(gpu.device, handle, nullptr);
    VK_CHECK(result);
    return handle;
}

void beginGraphics(VkCommandBuffer commands, std::span<ImageResource* const> colors, GpuImage* depth,
                   const GraphicsSpec& spec, VkExtent2D extent, bool resume, GpuImage* mask) {
    std::vector<VkRenderingAttachmentInfo> targets;
    targets.reserve(colors.size());
    for (auto* resource : colors) {
        auto& color = resource->images[resource->current];
        VkRenderingAttachmentInfo target{};
        target.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        target.imageView = color.view;
        target.imageLayout = color.layout;
        target.loadOp = spec.clear && !resume ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        if (spec.clear) {
            const auto& rgba = *spec.clear;
            target.clearValue.color = {{rgba[0], rgba[1], rgba[2], rgba[3]}};
        }
        targets.push_back(target);
    }

    if (mask) {
        VkRenderingAttachmentInfo target{};
        target.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
        target.imageView = mask->view;
        target.imageLayout = mask->layout;
        target.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        targets.push_back(target);
    }
    VkRenderingAttachmentInfo z{};
    z.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    if (depth) {
        z.imageView = depth->view;
        z.imageLayout = depth->layout;
        z.loadOp = resume ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR;
        z.storeOp = (depth->inspectable || depth->preserveDepth) ? VK_ATTACHMENT_STORE_OP_STORE : VK_ATTACHMENT_STORE_OP_DONT_CARE;
        z.clearValue.depthStencil = {0.0f, 0};
    }

    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea.extent = extent;
    info.layerCount = 1;
    info.colorAttachmentCount = static_cast<std::uint32_t>(targets.size());
    info.pColorAttachments = targets.data();
    info.pDepthAttachment = depth ? &z : nullptr;
    vkCmdBeginRendering(commands, &info);
    const VkViewport viewport{0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
    const VkRect2D scissor{{0, 0}, extent};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    vkCmdSetScissor(commands, 0, 1, &scissor);
}
}
