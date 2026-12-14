#include "rhi/RmlVulkanRenderInterface.hpp"
#include "sandbox/GraphicsPipeline.hpp"
#include <algorithm>

namespace vsb {
namespace {
struct Push {
    float scaleX, scaleY;
    rml::Point translation;
    unsigned mode, srgb;
};
enum Sampling : unsigned { ui, straight, premultiplied, hdr, rgb, scalar, shadow, field };

VkRect2D clip(VkExtent2D extent, const std::optional<rml::Rect>& scissor) {
    if (!scissor)
        return {{}, extent};
    const auto& rect = *scissor;
    const int width = static_cast<int>(extent.width), height = static_cast<int>(extent.height);
    const auto left = std::clamp(rect.x, 0, width), top = std::clamp(rect.y, 0, height);
    const auto right = std::clamp<std::int64_t>(static_cast<std::int64_t>(rect.x) + rect.width, left, width);
    const auto bottom = std::clamp<std::int64_t>(static_cast<std::int64_t>(rect.y) + rect.height, top, height);
    return {{left, top}, {static_cast<unsigned>(right - left), static_cast<unsigned>(bottom - top)}};
}
}

RmlVulkanRenderInterface::RmlVulkanRenderInterface(const VulkanContext& gpu) : gpu_(gpu) {
    constexpr VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                                                   VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo descriptors{};
    descriptors.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    descriptors.bindingCount = 1;
    descriptors.pBindings = &binding;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu_.device, &descriptors, nullptr, &setLayout_));
    cleanup_.push([this] { vkDestroyDescriptorSetLayout(gpu_.device, setLayout_, nullptr); });

    constexpr VkDescriptorPoolSize count{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2048};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool.maxSets = count.descriptorCount;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &count;
    VK_CHECK(vkCreateDescriptorPool(gpu_.device, &pool, nullptr, &pool_));
    cleanup_.push([this] { vkDestroyDescriptorPool(gpu_.device, pool_, nullptr); });

    const auto createSampler = [&](VkFilter filter, VkSampler& sampler) {
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = info.minFilter = filter;
        info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        VK_CHECK(vkCreateSampler(gpu_.device, &info, nullptr, &sampler));
        cleanup_.push([device = gpu_.device, sampler] { vkDestroySampler(device, sampler, nullptr); });
    };
    createSampler(VK_FILTER_LINEAR, linear_);
    createSampler(VK_FILTER_NEAREST, nearest_);

    constexpr VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo layout{};
    layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &setLayout_;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    VK_CHECK(vkCreatePipelineLayout(gpu_.device, &layout, nullptr, &layout_));
    cleanup_.push([this] { vkDestroyPipelineLayout(gpu_.device, layout_, nullptr); });
    constexpr std::uint8_t white[]{255, 255, 255, 255};
    white_ = generate(white, {1, 1});
    thumbnails_ = std::make_unique<Thumbnails>(gpu, linear_);
    thumbnails_->registerRml = [this](const GpuImage& image, DeletionQueue& entry) {
        const auto id = next_++;
        const auto descriptor = imageDescriptor(image, linear_, entry);
        textures_[id].descriptor = descriptor;
        ++borrowed_;
        // ThumbnailUse pins every request and upload until all referencing fences signal.
        entry.push([this,id]{ textures_.erase(id); --borrowed_; });
        return id;
    };
}

void RmlVulkanRenderInterface::configure(VkFormat format) {
    if (format_ == format)
        return;
    pipelineCleanup_.flush();
    ShaderCompiler compiler;
    const auto root = shaderPathFromUtf8(VSB_VIEWPORT_SHADER_DIR);
    const auto& vertex = compiler.compile(root / "rml_ui.vert", ShaderStage::vertex);
    const auto& fragment = compiler.compile(root / "rml_ui.frag", ShaderStage::fragment);
    constexpr VkVertexInputBindingDescription binding{0, sizeof(rml::Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    constexpr VkVertexInputAttributeDescription attributes[]{
        {0, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(rml::Vertex, position)},
        {1, 0, VK_FORMAT_R8G8B8A8_UNORM, offsetof(rml::Vertex, color)},
        {2, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(rml::Vertex, uv)}};
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = 1;
    input.pVertexBindingDescriptions = &binding;
    input.vertexAttributeDescriptionCount = 3;
    input.pVertexAttributeDescriptions = attributes;
    GraphicsSpec spec;
    spec.depth = false;
    spec.cull = CullMode::none;
    pipeline_ = graphicsPipeline(gpu_, layout_, spec, vertex, fragment, {}, {&format, 1}, true, &input);
    pipelineCleanup_.push([this] { vkDestroyPipeline(gpu_.device, pipeline_, nullptr); });
    format_ = format;
}

void RmlVulkanRenderInterface::bindViewport(const GpuImage& image, bool final, bool alpha, bool signedField, bool depth) {
    viewportMode_ = final ? (alpha ? premultiplied : straight) : signedField ? field : depth ? shadow :
                    image.format == VK_FORMAT_R16G16B16A16_SFLOAT ? hdr :
                    image.format == VK_FORMAT_R8G8B8A8_UNORM ? rgb : scalar;
    const auto sampler = final ? linear_ : nearest_;
    auto& descriptor = viewport_.at(slot_);
    if (!descriptor) {
        descriptor = imageDescriptor(image, sampler, viewportCleanup_);
        return;
    }
    VkDescriptorImageInfo info{sampler, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = descriptor;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(gpu_.device, 1, &write, 0, nullptr);
}

void RmlVulkanRenderInterface::releaseViewport() {
    viewportCleanup_.flush();
    viewport_.fill(VK_NULL_HANDLE);
    for (auto& slot : overlays_) {
        slot.resources.flush();
        slot.color = {};
    }
}

void RmlVulkanRenderInterface::render(VkCommandBuffer commands, VkImageView target, VkExtent2D extent) {
    thumbnails_->upload(commands);
    for (const auto& draw : draws_)
        if (draw.texture)
            upload(commands, *draw.texture);
    VkRenderingAttachmentInfo color{};
    color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color.imageView = target;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0.06f, 0.07f, 0.08f, 1.0f}};
    VkRenderingInfo render{};
    render.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    render.renderArea.extent = extent;
    render.layerCount = 1;
    render.colorAttachmentCount = 1;
    render.pColorAttachments = &color;
    vkCmdBeginRendering(commands, &render);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    const auto width = static_cast<float>(extent.width), height = static_cast<float>(extent.height);
    const VkViewport viewport{0, 0, width, height, 0, 1};
    vkCmdSetViewport(commands, 0, 1, &viewport);
    const bool srgb = format_ == VK_FORMAT_B8G8R8A8_SRGB || format_ == VK_FORMAT_R8G8B8A8_SRGB ||
                      format_ == VK_FORMAT_A8B8G8R8_SRGB_PACK32;
    for (const auto& draw : draws_) {
        const auto descriptor = draw.texture ? draw.texture->descriptor : viewport_.at(slot_);
        const auto scissor = clip(extent, draw.scissor);
        if (!descriptor || scissor.extent.width == 0 || scissor.extent.height == 0)
            continue;
        vkCmdSetScissor(commands, 0, 1, &scissor);
        const Push push{2.0f / width, 2.0f / height, draw.translation, draw.texture ? ui : viewportMode_, srgb};
        vkCmdPushConstants(commands, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof(push), &push);
        vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &descriptor, 0, nullptr);
        constexpr VkDeviceSize zero = 0;
        vkCmdBindVertexBuffers(commands, 0, 1, &draw.geometry->buffer, &zero);
        vkCmdBindIndexBuffer(commands, draw.geometry->buffer, draw.geometry->indexOffset, VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(commands, draw.geometry->count, 1, 0, 0, 0);
    }
    vkCmdEndRendering(commands);
}
}
