#pragma once
#include "sandbox/MeshLoader.hpp"
#include <memory>

namespace vsb {
struct TextureAsset;
VkDescriptorSetLayout createGltfMaterialLayout(const VulkanContext& gpu, DeletionQueue& cleanup);

class MaterialBindings {
public:
    MaterialBindings(const VulkanContext& gpu, VkDescriptorSetLayout layout, const MeshGeometry& mesh,
                     const std::shared_ptr<TextureAsset>& white);
    const std::vector<MeshPrimitive> primitives;
    VkDescriptorSet descriptor(std::size_t material) const { return descriptors_.at(material); }
    MeshAlphaMode alpha(std::size_t material) const { return alpha_.at(material); }
private:
    std::vector<VkDescriptorSet> descriptors_;
    std::vector<MeshAlphaMode> alpha_;
    std::vector<std::shared_ptr<TextureAsset>> textures_;
    DeletionQueue cleanup_;
};
}
