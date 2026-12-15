#include "sandbox/AssetUpload.hpp"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <fstream>
#include <limits>

namespace vsb {
AssetFile assetFile(const std::filesystem::path& path) {
    std::error_code error;
    const auto canonical = std::filesystem::canonical(path, error);
    if (error || !std::filesystem::is_regular_file(canonical, error))
        throw std::runtime_error("File does not exist or is not a regular file");
    const auto bytes = std::filesystem::file_size(canonical, error);
    if (error)
        throw std::runtime_error("Cannot read the file size");
    if (!bytes)
        throw std::runtime_error("File is empty");
    const auto stamp = std::filesystem::last_write_time(canonical, error);
    if (error)
        throw std::runtime_error("Cannot read the file modification time");
    return {canonical, stamp, bytes};
}

std::vector<std::byte> readAsset(const AssetFile& file) {
    if (file.bytes > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max()) ||
        file.bytes > std::numeric_limits<std::size_t>::max())
        throw std::runtime_error("File is too large");
    std::vector<std::byte> bytes(static_cast<std::size_t>(file.bytes));
    std::ifstream stream(file.path, std::ios::binary);
    if (!stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) ||
        stream.peek() != std::char_traits<char>::eof() || assetFile(file.path) != file)
        throw std::runtime_error("Cannot read the complete asset or it changed during loading");
    return bytes;
}

namespace {
VkBuffer allocateBuffer(const VulkanContext& gpu, DeletionQueue& cleanup, VkDeviceSize size,
    VkBufferUsageFlags usage, VmaAllocationCreateInfo memory, VmaAllocation& allocation,
    VmaAllocationInfo* details) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    VkBuffer buffer = VK_NULL_HANDLE;
    VK_CHECK(vmaCreateBuffer(gpu.allocator, &info, &memory, &buffer, &allocation, details));
    cleanup.push([allocator = gpu.allocator, handle = buffer, allocation] {
        vmaDestroyBuffer(allocator, handle, allocation);
    });
    return buffer;
}
}

VkBuffer stageAsset(const VulkanContext& gpu, DeletionQueue& cleanup, std::span<const std::byte> bytes) {
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT;
    VmaAllocation allocation = nullptr;
    VmaAllocationInfo details{};
    const auto buffer = allocateBuffer(gpu, cleanup, bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                       memory, allocation, &details);
    std::memcpy(details.pMappedData, bytes.data(), bytes.size());
    VK_CHECK(vmaFlushAllocation(gpu.allocator, allocation, 0, VK_WHOLE_SIZE));
    return buffer;
}

BinaryBuffer::BinaryBuffer(const VulkanContext& gpu, AssetFile source, std::uint32_t elementStride)
    : file(std::move(source)), stride(elementStride) {
    auto extension = file.path.extension().u8string();
    std::ranges::transform(extension, extension.begin(), [](char8_t c) {
        return static_cast<char8_t>(std::tolower(static_cast<unsigned char>(c)));
    });
    const bool neural = extension == u8".vsbnn";
    if (neural && file.bytes > 32 + 8 * (16 + 4 * 129 * 128))
        throw std::runtime_error("VSBN exceeds maximum model size");
    auto bytes = readAsset(file);
    if (neural) {
        if (stride != 4) throw std::runtime_error("VSBN requires stride 4");
        bytes = decodeModel(bytes, model.emplace());
    }
    gpuBytes = bytes.size();
    initialData = stageAsset(gpu, cleanup_, bytes);
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    memory.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VmaAllocation allocation = nullptr;
    deviceBuffer = allocateBuffer(gpu, cleanup_, gpuBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
        VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
        VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, memory, allocation, nullptr);
}
}
