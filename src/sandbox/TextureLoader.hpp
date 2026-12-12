#pragma once
#include "sandbox/AssetUpload.hpp"
#include "sandbox/Manifest.hpp"
#include <memory>
#include <tuple>

namespace vsb {
struct TextureSampler {
    TextureSampler(VkDevice device, VkFilter filter, VkSamplerAddressMode wrap, std::uint32_t levels);
    VkSampler handle = VK_NULL_HANDLE;
private:
    DeletionQueue cleanup_;
};

struct TextureAsset {
    VkImageView view = VK_NULL_HANDLE;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;
    std::uint32_t levels = 1;
    std::shared_ptr<TextureSampler> sampler;
    DeletionQueue cleanup;
};

std::string_view textureFormat(VkFormat format);
std::shared_ptr<TextureAsset> makeWhiteTexture(const VulkanContext& gpu, std::shared_ptr<TextureSampler> sampler);

class TextureCache {
public:
    std::shared_ptr<TextureAsset> get(const VulkanContext& gpu, const TextureSpec& spec, bool force);

private:
    struct Entry {
        AssetFile file;
        TextureSpec spec;
        std::weak_ptr<TextureAsset> texture;
    };
    std::vector<Entry> entries_;
    std::map<std::tuple<VkFilter, VkSamplerAddressMode, std::uint32_t>, std::weak_ptr<TextureSampler>> samplers_;
};
}
