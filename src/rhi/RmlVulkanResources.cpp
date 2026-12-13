#include "rhi/RmlVulkanRenderInterface.hpp"
#include "core/PathText.hpp"
#include <stb_image.h>
#include <algorithm>
#include <cstring>
#include <fstream>

namespace vsb {
VkBuffer RmlVulkanRenderInterface::uploadBuffer(VkBufferUsageFlags usage, std::span<const std::byte> bytes,
                                                DeletionQueue& cleanup) {
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.usage = usage;
    info.size = bytes.size();
    VmaAllocationCreateInfo request{};
    request.usage = VMA_MEMORY_USAGE_AUTO;
    request.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation{};
    VmaAllocationInfo memory{};
    VK_CHECK(vmaCreateBuffer(gpu_.allocator, &info, &request, &buffer, &allocation, &memory));
    cleanup.push([allocator = gpu_.allocator, buffer, allocation] { vmaDestroyBuffer(allocator, buffer, allocation); });
    std::memcpy(memory.pMappedData, bytes.data(), bytes.size());
    VK_CHECK(vmaFlushAllocation(gpu_.allocator, allocation, 0, VK_WHOLE_SIZE));
    return buffer;
}

VkDescriptorSet RmlVulkanRenderInterface::imageDescriptor(const GpuImage& image, VkSampler sampler,
                                                          DeletionQueue& cleanup) {
    VkDescriptorSetAllocateInfo request{};
    request.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    request.descriptorPool = pool_;
    request.descriptorSetCount = 1;
    request.pSetLayouts = &setLayout_;
    VkDescriptorSet set{};
    VK_CHECK(vkAllocateDescriptorSets(gpu_.device, &request, &set));
    cleanup.push([device = gpu_.device, pool = pool_, set] { vkFreeDescriptorSets(device, pool, 1, &set); });
    VkDescriptorImageInfo info{sampler, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(gpu_.device, 1, &write, 0, nullptr);
    return set;
}

rml::Handle RmlVulkanRenderInterface::compile(std::span<const rml::Vertex> vertices, std::span<const int> indices) {
    static_assert(sizeof(int) == 4 && sizeof(rml::Vertex) == 20);
    if (vertices.empty() || indices.empty())
        return 0;
    const auto id = next_++;
    auto& geometry = geometries_[id];
    geometry.indexOffset = vertices.size_bytes();
    geometry.count = static_cast<std::uint32_t>(indices.size());
    std::vector<std::byte> bytes(vertices.size_bytes() + indices.size_bytes());
    std::memcpy(bytes.data(), vertices.data(), vertices.size_bytes());
    std::memcpy(bytes.data() + vertices.size_bytes(), indices.data(), indices.size_bytes());
    try {
        geometry.buffer = uploadBuffer(VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                                       bytes, geometry.cleanup);
    } catch (...) {
        geometries_.erase(id);
        throw;
    }
    return id;
}

void RmlVulkanRenderInterface::releaseGeometry(rml::Handle id) {
    if (auto item = geometries_.find(id); item != geometries_.end())
        item->second.released = true;
}

rml::Handle RmlVulkanRenderInterface::generate(std::span<const std::uint8_t> rgba, rml::Size size) {
    if (size.width <= 0 || size.height <= 0 ||
        static_cast<std::uint64_t>(size.width) * size.height * 4 != rgba.size())
        return 0;
    const auto id = next_++;
    auto& texture = textures_[id];
    try {
        texture.image = allocateImage(gpu_, texture.cleanup,
            {static_cast<std::uint32_t>(size.width), static_cast<std::uint32_t>(size.height)},
            VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            VK_IMAGE_ASPECT_COLOR_BIT);
        texture.staging = uploadBuffer(VK_BUFFER_USAGE_TRANSFER_SRC_BIT, std::as_bytes(rgba), texture.stagingCleanup);
        texture.descriptor = imageDescriptor(texture.image, linear_, texture.cleanup);
    } catch (...) {
        textures_.erase(id);
        throw;
    }
    return id;
}

void RmlVulkanRenderInterface::releaseTexture(rml::Handle id) {
    if (auto item = textures_.find(id); item != textures_.end())
        item->second.released = true;
}

rml::Handle RmlVulkanRenderInterface::load(std::string_view path, rml::Size& size) {
    std::ifstream input(pathFromText(path), std::ios::binary | std::ios::ate);
    const auto length = input.tellg();
    if (length <= 0 || length > std::numeric_limits<int>::max())
        return 0;
    std::vector<stbi_uc> bytes(static_cast<std::size_t>(length));
    if (!input.seekg(0).read(reinterpret_cast<char*>(bytes.data()), length))
        return 0;
    int channels = 0;
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels(
        stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &size.width, &size.height,
                              &channels, STBI_rgb_alpha), stbi_image_free);
    if (!pixels)
        return 0;
    const std::span rgba(pixels.get(), static_cast<std::size_t>(size.width) * size.height * 4);
    for (std::size_t i = 0; i < rgba.size(); i += 4)
        for (int channel = 0; channel < 3; ++channel)
            rgba[i + channel] = static_cast<stbi_uc>((rgba[i + channel] * rgba[i + 3] + 127) / 255);
    return generate(rgba, size);
}

void RmlVulkanRenderInterface::begin(std::size_t slot) {
    // FrameRenderer has waited for this slot. Other slots can still own draws or texture uploads.
    draws_.clear();
    thumbnails_->begin(slot);
    slot_ = slot;
    slotBit_ = 1u << slot;
    for (auto& [id, texture] : textures_) {
        if (texture.stagingSlot == slotBit_) {
            texture.stagingCleanup.flush();
            texture.staging = VK_NULL_HANDLE;
            texture.stagingSlot = 0;
        }
        texture.slots &= ~slotBit_;
    }
    for (auto& [id, geometry] : geometries_)
        geometry.slots &= ~slotBit_;
    const auto retired = [](const auto& item) { return item.second.released && item.second.slots == 0; };
    std::erase_if(geometries_, retired);
    std::erase_if(textures_, retired);
}

void RmlVulkanRenderInterface::draw(rml::Handle geometry, rml::Handle texture, rml::Point translation,
                                   const rml::Rect* scissor) {
    auto& vertices = geometries_.at(geometry);
    auto* sampled = texture == rml::viewportTexture ? nullptr : &textures_.at(texture ? texture : white_);
    draws_.push_back({&vertices, sampled, translation, scissor ? std::optional(*scissor) : std::nullopt});
    vertices.slots |= slotBit_;
    if (sampled)
        sampled->slots |= slotBit_;
}

void RmlVulkanRenderInterface::upload(VkCommandBuffer commands, Texture& texture) {
    if (!texture.staging || texture.stagingSlot)
        return;
    transition(commands, texture.image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {texture.image.extent.width, texture.image.extent.height, 1};
    vkCmdCopyBufferToImage(commands, texture.staging, texture.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    transition(commands, texture.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    texture.stagingSlot = slotBit_;
}
}
