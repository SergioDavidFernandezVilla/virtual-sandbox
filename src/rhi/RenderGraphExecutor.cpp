#include "rhi/RenderGraphExecutor.hpp"
#include "sandbox/GpuResources.hpp"

namespace vsb {
namespace {
VkPipelineStageFlags2 stages(unsigned mask) {
    VkPipelineStageFlags2 result = 0;
    if (mask & rg::compute) result |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (mask & rg::vertex) result |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if (mask & rg::fragment) result |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    if (mask & rg::color_output) result |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    if (mask & rg::early_depth) result |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT;
    if (mask & rg::late_depth) result |= VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    if (mask & rg::copy) result |= VK_PIPELINE_STAGE_2_COPY_BIT;
    if (mask & rg::clear) result |= VK_PIPELINE_STAGE_2_CLEAR_BIT;
    return result;
}

VkAccessFlags2 access(unsigned mask) {
    VkAccessFlags2 result = 0;
    if (mask & rg::color_read) result |= VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
    if (mask & rg::color_write) result |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    if (mask & rg::depth_read) result |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    if (mask & rg::depth_write) result |= VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (mask & rg::sampled_read) result |= VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    if (mask & rg::storage_read) result |= VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    if (mask & rg::storage_write) result |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
    if (mask & rg::transfer_read) result |= VK_ACCESS_2_TRANSFER_READ_BIT;
    if (mask & rg::transfer_write) result |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
    return result;
}

VkImageLayout layout(rg::Layout value) {
    constexpr VkImageLayout layouts[]{VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL};
    return layouts[static_cast<unsigned>(value)];
}
}

unsigned renderGraphStages(VkShaderStageFlags stages) {
    unsigned result = 0;
    if (stages & VK_SHADER_STAGE_COMPUTE_BIT) result |= rg::compute;
    if (stages & VK_SHADER_STAGE_VERTEX_BIT) result |= rg::vertex;
    if (stages & VK_SHADER_STAGE_FRAGMENT_BIT) result |= rg::fragment;
    return result;
}

void RenderGraphExecutor::apply(VkCommandBuffer commands, std::span<const rg::Barrier> barriers,
                                GpuResources& resources) const {
    if (barriers.empty())
        return;
    std::vector<VkImageMemoryBarrier2> images;
    std::vector<VkBufferMemoryBarrier2> buffers;
    const auto scope = [](auto& native, const rg::Barrier& barrier) {
        native.srcStageMask = stages(barrier.source.stages);
        native.srcAccessMask = access(barrier.source.access);
        native.dstStageMask = stages(barrier.destination.stages);
        native.dstAccessMask = access(barrier.destination.access);
        native.srcQueueFamilyIndex = native.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    };
    for (const auto& barrier : barriers) {
        if (barrier.kind == rg::Kind::buffer) {
            VkBufferMemoryBarrier2 native{};
            native.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
            scope(native, barrier);
            native.buffer = resources.buffers.at(barrier.resource).handle;
            native.size = VK_WHOLE_SIZE;
            buffers.push_back(native);
        } else {
            auto& image = barrier.kind == rg::Kind::depth ? *depth.at(barrier.resource) :
                resources.images.at(barrier.resource).images[barrier.side];
            VkImageMemoryBarrier2 native{};
            native.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            scope(native, barrier);
            native.image = image.image;
            native.oldLayout = layout(barrier.oldLayout);
            native.newLayout = layout(barrier.newLayout);
            native.subresourceRange = {image.aspect, 0, 1, 0, 1};
            images.push_back(native);
            image.layout = native.newLayout;
        }
    }
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = static_cast<std::uint32_t>(images.size());
    dependency.pImageMemoryBarriers = images.data();
    dependency.bufferMemoryBarrierCount = static_cast<std::uint32_t>(buffers.size());
    dependency.pBufferMemoryBarriers = buffers.data();
    vkCmdPipelineBarrier2(commands, &dependency);
}
}
