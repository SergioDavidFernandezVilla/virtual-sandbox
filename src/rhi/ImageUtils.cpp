#include "rhi/ImageUtils.hpp"
#include <stb_image_write.h>
#include <cmath>
#include <fstream>
#include <limits>

namespace vsb {
namespace {
constexpr VkImageSubresourceRange colorRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};

struct Access {
    VkPipelineStageFlags2 stage;
    VkAccessFlags2 mask;
};

Access access(VkImageLayout layout) {
    switch (layout) {
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return {VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT};
    default:
        return {VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
    }
}


void writePngBytes(void* context, void* bytes, int size) {
    static_cast<std::ofstream*>(context)->write(static_cast<const char*>(bytes), size);
}
}

void transition(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to) {
    const auto source = access(from);
    const auto target = access(to);
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = source.stage;
    barrier.srcAccessMask = source.mask;
    barrier.dstStageMask = target.stage;
    barrier.dstAccessMask = target.mask;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = colorRange;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

DrawImage::DrawImage(const VulkanContext& gpu, VkExtent2D size) : extent(size) {
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = drawFormat;
    info.extent = {size.width, size.height, 1};
    info.mipLevels = 1;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                 VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

    VkImageFormatProperties limits{};
    VK_CHECK(vkGetPhysicalDeviceImageFormatProperties(gpu.physical, info.format, info.imageType,
        info.tiling, info.usage, info.flags, &limits));
    if (size.width > limits.maxExtent.width || size.height > limits.maxExtent.height)
        throw std::runtime_error("Resolution exceeds the GPU image size limit");

    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VmaAllocation allocation = nullptr;
    VK_CHECK(vmaCreateImage(gpu.allocator, &info, &memory, &image, &allocation, nullptr));
    cleanup_.push([this, allocator = gpu.allocator, allocation] {
        vmaDestroyImage(allocator, image, allocation);
    });

    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = drawFormat;
    view.subresourceRange = colorRange;
    VK_CHECK(vkCreateImageView(gpu.device, &view, nullptr, &view_));
    cleanup_.push([this, device = gpu.device] { vkDestroyImageView(device, view_, nullptr); });
}

void DrawImage::clear(VkCommandBuffer commands, std::uint64_t frame) {
    transition(commands, image, layout_, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    const float phase = static_cast<float>(frame % 360) * 0.01745329252f;
    VkRenderingAttachmentInfo color{};
    color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color.imageView = view_;
    color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.clearValue.color = {{0.24f + 0.18f * std::sin(phase),
                               0.35f + 0.22f * std::sin(phase + 2.1f),
                               0.60f + 0.24f * std::sin(phase + 4.2f), 1.0f}};
    VkRenderingInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering.renderArea.extent = extent;
    rendering.layerCount = 1;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachments = &color;
    vkCmdBeginRendering(commands, &rendering);
    vkCmdEndRendering(commands);
    layout_ = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    transition(commands, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, layout_);
}

Readback::Readback(VmaAllocator allocator, VkExtent2D extent)
    : allocator_(allocator), extent_(extent) {
    const auto bytes = VkDeviceSize{extent.width} * extent.height * 4;
    if (bytes > static_cast<VkDeviceSize>(std::numeric_limits<int>::max()) / 2)
        throw std::runtime_error("Resolution is too large for PNG export");
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo details{};
    VK_CHECK(vmaCreateBuffer(allocator_, &info, &memory, &buffer_, &allocation_, &details));
    cleanup_.push([this] { vmaDestroyBuffer(allocator_, buffer_, allocation_); });
    pixels_ = details.pMappedData;
}

void Readback::copy(VkCommandBuffer commands, VkImage source) const {
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent_.width, extent_.height, 1};
    vkCmdCopyImageToBuffer(commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer_, 1, &region);

    VkBufferMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = buffer_;
    barrier.size = VK_WHOLE_SIZE;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

void Readback::save(const std::filesystem::path& path) const {
    VK_CHECK(vmaInvalidateAllocation(allocator_, allocation_, 0, VK_WHOLE_SIZE));
    std::ofstream output(path, std::ios::binary);
    if (!output || !stbi_write_png_to_func(writePngBytes, &output, static_cast<int>(extent_.width),
            static_cast<int>(extent_.height), 4, pixels_, static_cast<int>(extent_.width * 4)))
        throw std::runtime_error("Cannot encode or open output PNG");
    output.close();
    if (!output)
        throw std::runtime_error("Cannot write output PNG");
}
}
