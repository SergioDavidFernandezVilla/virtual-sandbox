#include "sandbox/TextureLoader.hpp"
#include "rhi/Frame.hpp"
#include "sandbox/GpuResources.hpp"
#include "sandbox/MeshLoader.hpp"
#include <glm/gtc/packing.hpp>
#include <stb_image.h>
#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <limits>

namespace vsb {
namespace {
struct Pixels {
    VkExtent2D extent;
    VkFormat format;
    std::vector<std::byte> bytes;
    bool hdr;
};

std::size_t pixelCount(int width, int height) {
    if (width <= 0 || height <= 0 || static_cast<std::size_t>(width) >
            std::numeric_limits<std::size_t>::max() / static_cast<std::size_t>(height) / 16)
        throw std::runtime_error("Invalid texture dimensions");
    return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

Pixels decode(std::span<const std::byte> bytes, const TextureSpec& spec) {
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        throw std::runtime_error("Invalid texture input length");
    const auto* data = reinterpret_cast<const stbi_uc*>(bytes.data());
    const auto length = static_cast<int>(bytes.size());
    auto extension = displayPath(spec.path.extension());
    std::ranges::transform(extension, extension.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    const bool hdr = extension == ".hdr" || stbi_is_hdr_from_memory(data, length) != 0;
    int w = 0, h = 0, channels = 0;
    if (hdr) {
        if (spec.srgb.value_or(false))
            throw std::runtime_error("HDR textures must use linear color");
        std::unique_ptr<float, decltype(&stbi_image_free)> image(
            stbi_loadf_from_memory(data, length, &w, &h, &channels, STBI_rgb_alpha), stbi_image_free);
        if (!image)
            throw std::runtime_error("Cannot decode HDR texture");
        const auto count = pixelCount(w, h);
        const auto extent = VkExtent2D{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)};
        if (spec.fullPrecision.value_or(false)) {
            const auto raw = std::as_bytes(std::span(image.get(), count * 4));
            return {extent, VK_FORMAT_R32G32B32A32_SFLOAT, {raw.begin(), raw.end()}, true};
        }
        std::vector<std::uint64_t> packed(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto* rgba = image.get() + i * 4;
            const auto value = glm::clamp(glm::vec4(rgba[0], rgba[1], rgba[2], rgba[3]), 0.0f, 65504.0f);
            packed[i] = glm::packHalf4x16(value);
        }
        const auto raw = std::as_bytes(std::span(packed));
        return {extent, VK_FORMAT_R16G16B16A16_SFLOAT, {raw.begin(), raw.end()}, true};
    }
    if (spec.fullPrecision.has_value())
        throw std::runtime_error("Texture format override requires an HDR texture");
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> image(
        stbi_load_from_memory(data, length, &w, &h, &channels, STBI_rgb_alpha), stbi_image_free);
    if (!image)
        throw std::runtime_error("Cannot decode PNG/JPG texture");
    const auto raw = std::as_bytes(std::span(image.get(), pixelCount(w, h) * 4));
    return {{static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)},
            spec.srgb.value_or(true) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM,
            {raw.begin(), raw.end()}, false};
}

void transitionMip(VkCommandBuffer commands, VkImage image, std::uint32_t level,
                   VkImageLayout oldLayout, VkImageLayout newLayout) {
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = oldLayout == VK_IMAGE_LAYOUT_UNDEFINED ? VK_PIPELINE_STAGE_2_NONE :
                           VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    else if (oldLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
        barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    const bool sampled = newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.dstStageMask = sampled ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    barrier.dstAccessMask = sampled ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT :
        newLayout == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL ? VK_ACCESS_2_TRANSFER_READ_BIT : VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.oldLayout = oldLayout;
    barrier.newLayout = newLayout;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dep);
}

void upload(const VulkanContext& gpu, const GpuImage& image, const Pixels& pixels, std::uint32_t levels) {
    DeletionQueue staging;
    const auto buffer = stageAsset(gpu, staging, pixels.bytes);
    Frame frame(gpu, false);
    const auto commands = frame.begin();
    const auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    const auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    transitionMip(commands, image.image, 0, VK_IMAGE_LAYOUT_UNDEFINED, dst);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {pixels.extent.width, pixels.extent.height, 1};
    vkCmdCopyBufferToImage(commands, buffer, image.image, dst, 1, &copy);
    auto width = static_cast<std::int32_t>(pixels.extent.width);
    auto height = static_cast<std::int32_t>(pixels.extent.height);
    for (std::uint32_t i = 1; i < levels; ++i) {
        transitionMip(commands, image.image, i - 1, dst, src);
        transitionMip(commands, image.image, i, VK_IMAGE_LAYOUT_UNDEFINED, dst);
        const auto smallerWidth = std::max(1, width / 2);
        const auto smallerHeight = std::max(1, height / 2);
        VkImageBlit2 region{};
        region.sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;
        region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
        region.srcOffsets[1] = {width, height, 1};
        region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
        region.dstOffsets[1] = {smallerWidth, smallerHeight, 1};
        VkBlitImageInfo2 info{};
        info.sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2;
        info.srcImage = info.dstImage = image.image;
        info.srcImageLayout = src;
        info.dstImageLayout = dst;
        info.regionCount = 1;
        info.pRegions = &region;
        info.filter = VK_FILTER_LINEAR;
        vkCmdBlitImage2(commands, &info);
        transitionMip(commands, image.image, i - 1, src, read);
        width = smallerWidth;
        height = smallerHeight;
    }
    transitionMip(commands, image.image, levels - 1, dst, read);
    frame.submit();
    frame.wait();
}

bool sameSettings(const TextureSpec& a, const TextureSpec& b) {
    return a.srgb == b.srgb && a.mipmaps == b.mipmaps && a.linear == b.linear &&
           a.repeat == b.repeat && a.fullPrecision == b.fullPrecision;
}
}

TextureSampler::TextureSampler(VkDevice device, VkFilter filter, VkSamplerAddressMode wrap, std::uint32_t levels, std::optional<VkFilter> mag,
                               std::optional<VkSamplerAddressMode> wrapV, std::optional<VkSamplerMipmapMode> mip) {
    VkSamplerCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    info.minFilter = filter;
    info.magFilter = mag.value_or(filter);
    info.mipmapMode = mip.value_or(filter == VK_FILTER_LINEAR ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST);
    info.addressModeU = info.addressModeW = wrap;
    info.addressModeV = wrapV.value_or(wrap);
    info.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    info.maxLod = static_cast<float>(levels - 1);
    VK_CHECK(vkCreateSampler(device, &info, nullptr, &handle));
    cleanup_.push([device, sampler = handle] { vkDestroySampler(device, sampler, nullptr); });
}

std::shared_ptr<TextureAsset> TextureCache::get(const VulkanContext& gpu, const TextureSpec& spec, bool force) {
    auto file = assetFile(spec.path);
    std::erase_if(entries_, [](const Entry& entry) { return entry.texture.expired(); });
    if (!force) {
        for (const auto& entry : entries_) {
            if (entry.file == file && sameSettings(entry.spec, spec)) {
                if (auto cached = entry.texture.lock())
                    return cached;
            }
        }
    }

    const auto pixels = decode(readAsset(file), spec);
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(gpu.physical, pixels.format, &properties);
    const auto features = properties.optimalTilingFeatures;
    const bool linear = (features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    constexpr auto blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    const auto levels = spec.mipmaps && linear && (features & blit) == blit ?
        std::bit_width(std::max(pixels.extent.width, pixels.extent.height)) : 1u;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (levels > 1)
        usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    auto texture = std::make_shared<TextureAsset>();
    texture->extent = pixels.extent;
    texture->format = pixels.format;
    texture->levels = levels;
    const auto image = allocateImage(gpu, texture->cleanup, pixels.extent, pixels.format, usage,
                                     VK_IMAGE_ASPECT_COLOR_BIT, levels);
    texture->view = image.view;
    upload(gpu, image, pixels, levels);

    const auto filter = spec.linear && linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    const auto wrap = spec.repeat.value_or(!pixels.hdr) ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    std::erase_if(samplers_, [](const auto& item) { return item.second.expired(); });
    auto& sampler = samplers_[{filter, wrap, levels}];
    texture->sampler = sampler.lock();
    if (!texture->sampler) {
        texture->sampler = std::make_shared<TextureSampler>(gpu.device, filter, wrap, levels);
        sampler = texture->sampler;
    }
    entries_.push_back({std::move(file), spec, texture});
    return texture;
}

std::shared_ptr<TextureAsset> loadMaterialTexture(const VulkanContext& gpu, std::span<const std::byte> bytes,
                                                 const MeshTexture& settings, bool srgb) {
    TextureSpec spec;
    spec.srgb = srgb;
    const auto pixels = decode(bytes, spec);
    if (pixels.hdr)
        throw std::runtime_error("Core glTF material images require PNG or JPEG");
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(gpu.physical, pixels.format, &properties);
    const auto features = properties.optimalTilingFeatures;
    const bool linear = (features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    constexpr auto blit = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    const auto levels = settings.mipmaps && linear && (features & blit) == blit ?
        std::bit_width(std::max(pixels.extent.width, pixels.extent.height)) : 1u;
    auto result = std::make_shared<TextureAsset>();
    result->format = pixels.format;
    result->extent = pixels.extent;
    result->levels = levels;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (levels > 1) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const auto image = allocateImage(gpu, result->cleanup, pixels.extent, pixels.format, usage,
                                     VK_IMAGE_ASPECT_COLOR_BIT, levels);
    result->view = image.view;
    result->sampler = std::make_shared<TextureSampler>(gpu.device, linear ? settings.min : VK_FILTER_NEAREST,
        settings.wrapS, levels, linear ? settings.mag : VK_FILTER_NEAREST, settings.wrapT,
        linear ? settings.mip : VK_SAMPLER_MIPMAP_MODE_NEAREST);
    upload(gpu, image, pixels, levels);
    return result;
}

std::string_view textureFormat(VkFormat format) {
    switch (format) {
    case VK_FORMAT_R8G8B8A8_SRGB: return "rgba8_srgb";
    case VK_FORMAT_R8G8B8A8_UNORM: return "rgba8";
    case VK_FORMAT_R16G16B16A16_SFLOAT: return "rgba16f";
    case VK_FORMAT_R32G32B32A32_SFLOAT: return "rgba32f";
    default: return "unknown";
    }
}

std::shared_ptr<TextureAsset> makeWhiteTexture(const VulkanContext& gpu, std::shared_ptr<TextureSampler> sampler) {
    const Pixels pixels{{1, 1}, VK_FORMAT_R8G8B8A8_UNORM, std::vector(4, std::byte{0xff}), false};
    auto texture = std::make_shared<TextureAsset>();
    texture->extent = pixels.extent;
    texture->format = pixels.format;
    texture->sampler = std::move(sampler);
    const auto image = allocateImage(gpu, texture->cleanup, pixels.extent, pixels.format,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    texture->view = image.view;
    upload(gpu, image, pixels, 1);
    return texture;
}
}
