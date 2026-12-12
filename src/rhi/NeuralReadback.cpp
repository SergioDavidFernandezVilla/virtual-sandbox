#include "rhi/NeuralReadback.hpp"
#include <cstring>

namespace vsb {
NeuralReadback::NeuralReadback(const VulkanContext& gpu) : allocator_(gpu.allocator) {
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = sizeof(NeuralMetrics);
    buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    for (auto& slot : slots_) {
        VmaAllocationInfo info{};
        VK_CHECK(vmaCreateBuffer(allocator_, &buffer, &memory, &slot.buffer, &slot.allocation, &info));
        slot.mapped = info.pMappedData;
        cleanup_.push([allocator = allocator_, slot] { vmaDestroyBuffer(allocator, slot.buffer, slot.allocation); });
    }
}

void NeuralReadback::copy(VkCommandBuffer commands, std::size_t slot, VkBuffer summary) const {
    const VkBufferCopy range{0, 0, sizeof(NeuralMetrics)};
    vkCmdCopyBuffer(commands, summary, slots_.at(slot).buffer, 1, &range);
    VkBufferMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.buffer = slots_.at(slot).buffer;
    barrier.size = range.size;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.bufferMemoryBarrierCount = 1;
    dependency.pBufferMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

NeuralMetrics NeuralReadback::collect(std::size_t slot) const {
    const auto& src = slots_.at(slot);
    VK_CHECK(vmaInvalidateAllocation(allocator_, src.allocation, 0, sizeof(NeuralMetrics)));
    NeuralMetrics metrics;
    std::memcpy(&metrics, src.mapped, sizeof metrics);
    return metrics;
}
}
