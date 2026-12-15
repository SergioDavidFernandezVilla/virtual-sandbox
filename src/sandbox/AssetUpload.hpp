#pragma once
#include "rhi/VulkanContext.hpp"
#include "sandbox/NeuralModel.hpp"
#include <optional>
#include <filesystem>
#include <span>

namespace vsb {
struct AssetFile {
    std::filesystem::path path;
    std::filesystem::file_time_type mtime;
    std::uintmax_t bytes;
    bool operator==(const AssetFile&) const = default;
};

AssetFile assetFile(const std::filesystem::path& path);
std::vector<std::byte> readAsset(const AssetFile& file);
VkBuffer stageAsset(const VulkanContext& gpu, DeletionQueue& cleanup, std::span<const std::byte> bytes);

struct BinaryBuffer {
    BinaryBuffer(const VulkanContext& gpu, AssetFile file, std::uint32_t stride);

    std::optional<NeuralModel> model;
    AssetFile file;
    std::uint32_t stride;
    VkDeviceSize gpuBytes{};
    VkBuffer deviceBuffer = VK_NULL_HANDLE;
    VkBuffer initialData = VK_NULL_HANDLE;

private:
    DeletionQueue cleanup_;
};
}
