#pragma once
#include "sandbox/AssetUpload.hpp"
#include "sandbox/Manifest.hpp"
#include <memory>
#include <tuple>

namespace vsb {
struct MeshTexture;
struct EnvironmentKey;
class EnvironmentMaps;
class ShaderCompiler;

struct TextureSampler {
    TextureSampler(VkDevice device, VkFilter filter, VkSamplerAddressMode wrap, std::uint32_t levels,
                   std::optional<VkFilter> mag = {}, std::optional<VkSamplerAddressMode> wrapV = {},
                   std::optional<VkSamplerMipmapMode> mip = {});
    VkSampler handle = VK_NULL_HANDLE;
private:
    DeletionQueue cleanup_;
};

struct TextureAsset {
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    std::uint32_t levels = 1;
    bool cube = false;
    std::shared_ptr<TextureSampler> sampler;
    DeletionQueue cleanup;
};

std::shared_ptr<TextureAsset> loadMaterialTexture(const VulkanContext& gpu, std::span<const std::byte> bytes,
                                                 const MeshTexture& settings, bool srgb);
std::string_view textureFormat(VkFormat format);
std::shared_ptr<TextureAsset> makeWhiteTexture(const VulkanContext& gpu, std::shared_ptr<TextureSampler> sampler);

class TextureCache {
public:
    std::shared_ptr<TextureAsset> get(const VulkanContext& gpu, const TextureSpec& spec, bool force);
    std::shared_ptr<EnvironmentMaps> environment(const VulkanContext& gpu, ShaderCompiler& compiler,
                                                  EnvironmentKey key, bool force = false);

private:
    struct Entry {
        AssetFile file;
        TextureSpec spec;
        std::weak_ptr<TextureAsset> texture;
    };
    std::vector<Entry> entries_;
    std::vector<std::weak_ptr<EnvironmentMaps>> environments_;
    std::map<std::tuple<VkFilter, VkSamplerAddressMode, std::uint32_t>, std::weak_ptr<TextureSampler>> samplers_;
};
}
