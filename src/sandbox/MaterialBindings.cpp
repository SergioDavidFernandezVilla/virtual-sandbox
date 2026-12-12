#include "sandbox/MaterialBindings.hpp"
#include "sandbox/TextureLoader.hpp"
#include <cstring>

namespace vsb {
VkDescriptorSetLayout createGltfMaterialLayout(const VulkanContext& gpu, DeletionQueue& cleanup) {
    std::array<VkDescriptorSetLayoutBinding, 6> bindings{};
    for (std::uint32_t i = 0; i < bindings.size(); ++i)
        bindings[i] = {i, i == 5 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = static_cast<std::uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu.device, &info, nullptr, &layout));
    cleanup.push([device = gpu.device, layout] { vkDestroyDescriptorSetLayout(device, layout, nullptr); });
    return layout;
}

namespace {
struct alignas(16) MaterialUniform {
    glm::vec4 base, emissive, factors, state;
};
static_assert(sizeof(MaterialUniform) == 64);
}

MaterialBindings::MaterialBindings(const VulkanContext& gpu, VkDescriptorSetLayout layout, const MeshGeometry& mesh,
                                   const std::shared_ptr<TextureAsset>& white)
    : primitives(mesh.primitives) {
    const auto count = static_cast<std::uint32_t>(mesh.materials.size());
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gpu.physical, &properties);
    const auto alignment = properties.limits.minUniformBufferOffsetAlignment;
    const auto stride = (sizeof(MaterialUniform) + alignment - 1) & ~(alignment - 1);
    VkBufferCreateInfo bufferInfo{};
    bufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferInfo.size = stride * count;
    bufferInfo.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = nullptr;
    VmaAllocationInfo allocationInfo{};
    VK_CHECK(vmaCreateBuffer(gpu.allocator, &bufferInfo, &memory, &buffer, &allocation, &allocationInfo));
    cleanup_.push([allocator = gpu.allocator, buffer, allocation] { vmaDestroyBuffer(allocator, buffer, allocation); });

    const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, count},
                                       {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 5 * count}};
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = count;
    poolInfo.poolSizeCount = 2;
    poolInfo.pPoolSizes = sizes;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorPool(gpu.device, &poolInfo, nullptr, &pool));
    cleanup_.push([device = gpu.device, pool] { vkDestroyDescriptorPool(device, pool, nullptr); });
    const std::vector<VkDescriptorSetLayout> layouts(count, layout);
    VkDescriptorSetAllocateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    set.descriptorPool = pool;
    set.descriptorSetCount = count;
    set.pSetLayouts = layouts.data();
    descriptors_.resize(count);
    VK_CHECK(vkAllocateDescriptorSets(gpu.device, &set, descriptors_.data()));
    std::map<std::tuple<std::size_t, bool, VkFilter, VkFilter, VkSamplerAddressMode,
                        VkSamplerAddressMode, VkSamplerMipmapMode, bool>, std::shared_ptr<TextureAsset>> cached;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto& material = mesh.materials.at(i);
        alpha_.push_back(material.alpha);
        const MaterialUniform constants{material.base, glm::vec4(material.emissive, 0),
            {material.metallic, material.roughness, material.normalScale, material.occlusionStrength},
            {static_cast<float>(material.alpha), material.alphaCutoff, material.doubleSided ? 1.0f : 0.0f,
             material.textures[2] ? 1.0f : 0.0f}};
        std::memcpy(static_cast<std::byte*>(allocationInfo.pMappedData) + stride * i, &constants, sizeof(constants));
        const VkDescriptorBufferInfo uniform{buffer, stride * i, sizeof(constants)};
        std::array<VkDescriptorImageInfo, 5> images{};
        std::array<VkWriteDescriptorSet, 6> writes{};
        for (std::uint32_t role = 0; role < images.size(); ++role) {
            auto texture = white;
            if (const auto& map = material.textures[role]) {
                const bool srgb = role == 0 || role == 4;
                const auto key = std::tuple{map->image, srgb, map->min, map->mag, map->wrapS, map->wrapT, map->mip,
                                           map->mipmaps};
                auto& candidate = cached[key];
                if (!candidate)
                    candidate = loadMaterialTexture(gpu, mesh.images.at(map->image), *map, srgb);
                texture = candidate;
            }
            images[role] = {texture->sampler->handle, texture->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        }
        for (std::uint32_t binding = 0; binding < writes.size(); ++binding) {
            auto& write = writes[binding];
            write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write.dstSet = descriptors_[i];
            write.dstBinding = binding;
            write.descriptorCount = 1;
            write.descriptorType = binding == 5 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER :
                                                 VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            if (binding == 5) write.pBufferInfo = &uniform;
            else write.pImageInfo = &images[binding];
        }
        vkUpdateDescriptorSets(gpu.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    }
    VK_CHECK(vmaFlushAllocation(gpu.allocator, allocation, 0, VK_WHOLE_SIZE));
    textures_.push_back(white);
    for (auto& [key, texture] : cached)
        textures_.push_back(std::move(texture));
}
}
