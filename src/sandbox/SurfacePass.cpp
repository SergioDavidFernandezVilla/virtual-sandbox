#include "sandbox/ExperimentPass.hpp"
#include "sandbox/SceneGpu.hpp"

namespace vsb {
void ExperimentPass::createSurfaceLayout() {
    constexpr auto stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutBinding bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, stages, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = 2;
    info.pBindings = bindings;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu_.device, &info, nullptr, &surfaceLayout_));
    cleanup_.push([this] { vkDestroyDescriptorSetLayout(gpu_.device, surfaceLayout_, nullptr); });
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = poolInfo.poolSizeCount = 1;
    poolInfo.pPoolSizes = &size;
    VkDescriptorPool pool{};
    VK_CHECK(vkCreateDescriptorPool(gpu_.device, &poolInfo, nullptr, &pool));
    cleanup_.push([this, pool] { vkDestroyDescriptorPool(gpu_.device, pool, nullptr); });
    VkDescriptorSetAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc.descriptorPool = pool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &surfaceLayout_;
    VK_CHECK(vkAllocateDescriptorSets(gpu_.device, &alloc, &surfaceSet_));
    VkDescriptorSetLayout sets[]{sceneLayout_, surfaceLayout_};
    VkPipelineLayoutCreateInfo config{};
    config.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    VkPushConstantRange index{stages, 0, sizeof(unsigned)};
    config.pushConstantRangeCount = 1;
    config.pPushConstantRanges = &index;
    config.setLayoutCount = 2;
    config.pSetLayouts = sets;
    VK_CHECK(vkCreatePipelineLayout(gpu_.device, &config, nullptr, &surfacePipelineLayout_));
    cleanup_.push([this] { vkDestroyPipelineLayout(gpu_.device, surfacePipelineLayout_, nullptr); });
}

VkPipeline ExperimentPass::surfacePipeline(bool inside, bool mask) {
    auto& pipeline = surfacePipelines_[unsigned(inside) + 2u * unsigned(mask)];
    if (pipeline)
        return pipeline;
    const bool shadow = colors_.empty();
    ShaderCompiler compiler;
    const std::filesystem::path dir = VSB_RENDER_2D_SHADER_DIR;
    const auto& vertex =
        compiler.compile(dir / (shadow ? "surfaceLight.slang" : "surfaceBox.slang"), ShaderStage::vertex);
    const auto& fragment = compiler.compile(dir / (shadow   ? "surfaceShadow.slang"
                                                   : mask   ? "surfaceMask.slang"
                                                   : inside ? "surfaceInside.slang"
                                                            : "surfaceOutside.slang"),
                                            ShaderStage::fragment);
    auto spec = *graphics_;
    spec.cull = inside ? CullMode::front : CullMode::back;
    const VkFormat format = mask ? VK_FORMAT_R8_UNORM : VK_FORMAT_R16G16B16A16_SFLOAT;
    pipeline = graphicsPipeline(gpu_, surfacePipelineLayout_, spec, vertex, fragment, {},
                                {&format, shadow ? 0u : 1u}, false, nullptr, mask);
    cleanup_.push([this, pipeline] { vkDestroyPipeline(gpu_.device, pipeline, nullptr); });
    return pipeline;
}

void ExperimentPass::recordSurface(VkCommandBuffer cmd, const std::string& selection) {
    const bool mask = !selection.empty();
    const bool shadow = colors_.empty();
    if (!scene_ || !layout.materialBindings || (mask && shadow) || scene_->surfaces.empty())
        return;
    if (!surfacePipelineLayout_)
        createSurfaceLayout();
    if (!mask) {
        auto buffers = scene_->surfaceBuffers();
        VkWriteDescriptorSet writes[2]{};
        for (unsigned i = 0; i < 2; ++i) {
            auto& w = writes[i];
            w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet = surfaceSet_;
            w.dstBinding = i;
            w.descriptorCount = 1;
            w.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            w.pBufferInfo = &buffers[i];
        }
        vkUpdateDescriptorSets(gpu_.device, 2, writes, 0, nullptr);
    }
    VkDescriptorSet sets[]{descriptor_, surfaceSet_};
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, surfacePipelineLayout_, 0, 2, sets, 0, nullptr);
    for (unsigned i = 0; i < scene_->surfaces.size(); ++i) {
        const auto& draw = scene_->surfaces[i];
        if ((shadow && !draw.shadow) || (mask && selection != draw.id))
            continue;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, surfacePipeline(!shadow && draw.inside, mask));
        // Uniform across the draw so the driver can use scalar loads for shared weights.
        vkCmdPushConstants(cmd, surfacePipelineLayout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(i), &i);
        vkCmdDraw(cmd, 36, 1, 0, 0);
    }
}
} // namespace vsb
