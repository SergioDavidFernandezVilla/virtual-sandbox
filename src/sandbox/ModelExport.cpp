#include "sandbox/Experiment.hpp"
#include "sandbox/AssetUpload.hpp"
#include <fstream>

namespace vsb {
void Experiment::saveModel(const std::filesystem::path& destination, unsigned dtype) const {
    if (!neural() || !metrics || metrics->hasNanInf)
        throw std::runtime_error("Cannot export an absent or nonfinite neural model");
    const auto& weights = resources_.buffers.at("weights");
    if (std::filesystem::exists(destination) &&
        std::filesystem::equivalent(destination, weights.binary->file.path))
        throw std::runtime_error("Cannot overwrite the input neural model");

    DeletionQueue cleanup;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = weights.bytes;
    info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo host{};
    host.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    host.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo mapped{};
    VkBuffer readback{};
    VmaAllocation memory{};
    VK_CHECK(vmaCreateBuffer(gpu_.allocator, &info, &host, &readback, &memory, &mapped));
    cleanup.push([this, readback, memory] { vmaDestroyBuffer(gpu_.allocator, readback, memory); });

    Frame frame(gpu_, false);
    auto commands = frame.begin();
    const auto barrier = [&](VkPipelineStageFlags2 from, VkAccessFlags2 write,
                             VkPipelineStageFlags2 to, VkAccessFlags2 read) {
        VkMemoryBarrier2 sync{};
        sync.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        sync.srcStageMask = from;
        sync.srcAccessMask = write;
        sync.dstStageMask = to;
        sync.dstAccessMask = read;
        VkDependencyInfo dep{};
        dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        dep.memoryBarrierCount = 1;
        dep.pMemoryBarriers = &sync;
        vkCmdPipelineBarrier2(commands, &dep);
    };
    barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
            VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferCopy copy{0, 0, weights.bytes};
    vkCmdCopyBuffer(commands, weights.handle, readback, 1, &copy);
    barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    frame.submit();
    frame.wait();
    VK_CHECK(vmaInvalidateAllocation(gpu_.allocator, memory, 0, weights.bytes));
    auto metadata = *weights.binary->model;
    metadata.dtype = dtype;
    const auto bytes = encodeModel({static_cast<const std::byte*>(mapped.pMappedData), weights.bytes}, metadata);
    std::ofstream output(destination, std::ios::binary);
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    output.close();
}
}
