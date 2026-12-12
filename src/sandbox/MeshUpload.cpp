#include "sandbox/MeshLoader.hpp"
#include "rhi/Frame.hpp"
#include <cstring>

namespace vsb {
namespace {
VkBuffer allocate(const VulkanContext& gpu, DeletionQueue& cleanup, VkDeviceSize bytes,
                  VkBufferUsageFlags usage, void** mapped = nullptr, VmaAllocation* staging = nullptr) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = bytes;
    info.usage = usage;
    VmaAllocationCreateInfo memory{};
    memory.usage = mapped ? VMA_MEMORY_USAGE_AUTO : VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (mapped)
        memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    else
        memory.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VmaAllocation allocation = nullptr;
    VmaAllocationInfo details{};
    VkBuffer buffer = VK_NULL_HANDLE;
    VK_CHECK(vmaCreateBuffer(gpu.allocator, &info, &memory, &buffer, &allocation, &details));
    cleanup.push([allocator = gpu.allocator, buffer, allocation] { vmaDestroyBuffer(allocator, buffer, allocation); });
    if (mapped) {
        *mapped = details.pMappedData;
        *staging = allocation;
    }
    return buffer;
}
}

GpuMesh::GpuMesh(const VulkanContext& gpu, const MeshGeometry& source)
    : indexCount_(static_cast<std::uint32_t>(source.indices.size())) {
    const auto vertexBytes = source.vertices.size() * sizeof(Vertex);
    const auto indexBytes = source.indices.size() * sizeof(std::uint32_t);
    constexpr auto usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                           VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    vertices_ = allocate(gpu, cleanup_, vertexBytes, usage | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    indices_ = allocate(gpu, cleanup_, indexBytes, usage | VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    DeletionQueue upload;
    void* mapped = nullptr;
    VmaAllocation allocation = nullptr;
    const auto staging = allocate(gpu, upload, vertexBytes + indexBytes,
                                  VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &mapped, &allocation);
    std::memcpy(mapped, source.vertices.data(), vertexBytes);
    std::memcpy(static_cast<std::byte*>(mapped) + vertexBytes, source.indices.data(), indexBytes);
    VK_CHECK(vmaFlushAllocation(gpu.allocator, allocation, 0, VK_WHOLE_SIZE));

    const Frame frame(gpu, false);
    const auto commands = frame.begin();
    VkBufferCopy copy{0, 0, vertexBytes};
    vkCmdCopyBuffer(commands, staging, vertices_, 1, &copy);
    copy = {vertexBytes, 0, indexBytes};
    vkCmdCopyBuffer(commands, staging, indices_, 1, &copy);

    VkMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT |
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
    frame.submit();
    frame.wait();
}

void GpuMesh::draw(VkCommandBuffer commands) const {
    draw(commands, MeshPrimitive{0, indexCount_});
}

void GpuMesh::draw(VkCommandBuffer commands, const MeshPrimitive& primitive) const {
    constexpr VkDeviceSize offset = 0;
    vkCmdBindVertexBuffers(commands, 0, 1, &vertices_, &offset);
    vkCmdBindIndexBuffer(commands, indices_, 0, VK_INDEX_TYPE_UINT32);
    vkCmdDrawIndexed(commands, primitive.count, 1, primitive.first, 0, 0);
}
}
