#include "rhi/RmlVulkanRenderInterface.hpp"
#include "sandbox/Experiment.hpp"
#include "sandbox/GraphicsPipeline.hpp"
#include <fstream>
#include <cstring>

namespace vsb {
namespace {
constexpr auto stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
constexpr auto capacity = 16384 * sizeof(HandleVertex);
using Matrices = std::array<glm::mat4, 2>;

ShaderBinary loadOverlay(const char* name) {
    ShaderBinary result;
    result.source = shaderPathFromUtf8(VSB_OVERLAY_DIR) / (std::string(name) + ".spv");
    std::ifstream input(result.source, std::ios::binary | std::ios::ate);
    const std::streamoff size = input.tellg();
    if (size <= 0 || size % 4)
        throw std::runtime_error("Missing or invalid overlay shader: " + std::string(name));
    result.words.resize(static_cast<size_t>(size) / 4);
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(result.words.data()), size))
        throw std::runtime_error("Cannot read overlay shader");
    return result;
}

void beginLayer(VkCommandBuffer cmd, GpuImage& image, const GpuImage* depth) {
    transition(cmd, image.image, image.layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VkRenderingAttachmentInfo color{}, z{};
    color.sType = z.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color.imageView = image.view;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    if (depth) {
        z.imageView = depth->view;
        z.imageLayout = depth->layout;
        z.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        z.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
    }
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea.extent = image.extent;
    info.layerCount = info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    info.pDepthAttachment = depth ? &z : nullptr;
    vkCmdBeginRendering(cmd, &info);
    const VkViewport viewport{0, 0, float(image.extent.width), float(image.extent.height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &info.renderArea);
}
void endLayer(VkCommandBuffer cmd, GpuImage& image) {
    vkCmdEndRendering(cmd);
    image.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    transition(cmd, image.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, image.layout);
}
} // namespace

auto RmlVulkanRenderInterface::overlayPipelines(bool depth) -> OverlayPipelines& {
    auto& p = pipelines_[depth];
    if (p.handles)
        return p;
    if (!overlayLayout_) {
        constexpr VkPushConstantRange range{stages, 0, sizeof(Matrices)};
        VkPipelineLayoutCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        info.setLayoutCount = info.pushConstantRangeCount = 1;
        info.pSetLayouts = &setLayout_;
        info.pPushConstantRanges = &range;
        VK_CHECK(vkCreatePipelineLayout(gpu_.device, &info, nullptr, &overlayLayout_));
        cleanup_.push([this] { vkDestroyPipelineLayout(gpu_.device, overlayLayout_, nullptr); });
    }
    auto create = [&](const char* vert, const char* frag, bool test, bool blend, VkFormat format,
                      const VkPipelineVertexInputStateCreateInfo* input = nullptr) {
        GraphicsSpec spec;
        spec.cull = CullMode::none;
        spec.depth = test;
        auto pipeline = graphicsPipeline(gpu_, overlayLayout_, spec, loadOverlay(vert), loadOverlay(frag), {},
                                         {&format, 1}, blend, input, depth);
        cleanup_.push([this, pipeline] { vkDestroyPipeline(gpu_.device, pipeline, nullptr); });
        return pipeline;
    };
    p.copy = create("overlay.vert", "copy.frag", false, false, drawFormat);
    if (depth)
        p.grid = create("overlay.vert", "grid.frag", true, true, drawFormat);
    VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription attrs[]{{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},
                                              {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(HandleVertex, tint)}};
    VkPipelineVertexInputStateCreateInfo input{};
    input.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    input.vertexBindingDescriptionCount = input.vertexAttributeDescriptionCount = 1;
    input.pVertexBindingDescriptions = &binding;
    input.pVertexAttributeDescriptions = attrs;
    p.mask = create("mask.vert", "mask.frag", depth, false, VK_FORMAT_R8_UNORM, &input);
    p.outline = create("overlay.vert", "outline.frag", false, true, drawFormat);
    binding.stride = sizeof(HandleVertex);
    attrs[0].format = VK_FORMAT_R32G32_SFLOAT;
    input.vertexAttributeDescriptionCount = 2;
    p.handles = create("handles.vert", "handles.frag", false, true, drawFormat, &input);
    return p;
}

GpuImage& RmlVulkanRenderInterface::prepareOverlay(const GpuImage& source) {
    auto& slot = overlays_[slot_]; // begin(slot) has retired this fence.
    if (!slot.color.image || slot.color.extent.width != source.extent.width ||
        slot.color.extent.height != source.extent.height) {
        slot.resources.flush();
        auto image = [&](VkFormat format) {
            return allocateImage(gpu_, slot.resources, source.extent, format,
                                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                 VK_IMAGE_ASPECT_COLOR_BIT);
        };
        slot.color = image(drawFormat);
        slot.mask = image(VK_FORMAT_R8_UNORM);
        slot.source = imageDescriptor(source, nearest_, slot.resources);
        slot.silhouette = imageDescriptor(slot.mask, nearest_, slot.resources);
        VkBufferCreateInfo buffer{};
        buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        buffer.size = capacity;
        buffer.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
        VmaAllocationCreateInfo request{};
        request.usage = VMA_MEMORY_USAGE_AUTO;
        request.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
        VmaAllocationInfo memory{};
        VK_CHECK(vmaCreateBuffer(gpu_.allocator, &buffer, &request, &slot.buffer, &slot.memory, &memory));
        slot.mapped = memory.pMappedData;
        slot.resources.push([this, &slot] { vmaDestroyBuffer(gpu_.allocator, slot.buffer, slot.memory); });
    }
    return slot.mask;
}

const GpuImage& RmlVulkanRenderInterface::compose(VkCommandBuffer cmd, const GpuImage& source, Experiment& experiment,
                                                  const Guides& guides) {
    const auto* depth = guides.flat ? nullptr : experiment.prepareSceneDepth(cmd);
    const auto& p = overlayPipelines(depth != nullptr);
    prepareOverlay(source);
    auto& slot = overlays_[slot_];
    const auto bind = [&](VkPipeline pipeline, VkDescriptorSet set = VK_NULL_HANDLE) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        if (set)
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, overlayLayout_, 0, 1, &set, 0, nullptr);
    };
    const auto push = [&](Matrices matrices) {
        vkCmdPushConstants(cmd, overlayLayout_, stages, 0, sizeof(matrices), matrices.data());
    };
    const bool neural = !guides.neural.empty() && experiment.sceneGpu()->selectionMask == &slot.mask &&
                        slot.mask.layout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (neural) {
        transition(cmd, slot.mask.image, slot.mask.layout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        slot.mask.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    } else if (!guides.mesh.empty()) {
        beginLayer(cmd, slot.mask, depth);
        bind(p.mask);
        push({guides.vp, guides.world});
        experiment.sceneGpu()->mesh(guides.mesh).draw(cmd);
        endLayer(cmd, slot.mask);
    }
    beginLayer(cmd, slot.color, depth);
    bind(p.copy, slot.source);
    vkCmdDraw(cmd, 3, 1, 0, 0);
    if (depth) {
        bind(p.grid);
        push({glm::inverse(guides.vp), guides.vp});
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    if (!guides.mesh.empty() || neural) {
        bind(p.outline, slot.silhouette);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    if (!guides.vertices.empty()) {
        const auto bytes = guides.vertices.size() * sizeof(HandleVertex);
        if (bytes > capacity)
            throw std::length_error("Viewport geometry overflow");
        std::memcpy(slot.mapped, guides.vertices.data(), bytes);
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, slot.memory, 0, bytes));
        bind(p.handles);
        constexpr VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(cmd, 0, 1, &slot.buffer, &offset);
        vkCmdDraw(cmd, static_cast<unsigned>(guides.vertices.size()), 1, 0, 0);
    }
    endLayer(cmd, slot.color);
    return slot.color;
}
} // namespace vsb
