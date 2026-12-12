#include "sandbox/GltfMaterials.hpp"
#include "sandbox/AssetUpload.hpp"
#include "sandbox/MeshLoader.hpp"
#include <fastgltf/types.hpp>
#include <span>
#include <stdexcept>

namespace vsb {
namespace {
std::span<const std::byte> sourceBytes(const fastgltf::DataSource& source) {
    return std::visit([](const auto& data) -> std::span<const std::byte> {
        if constexpr (requires { data.bytes.data(); })
            return {data.bytes.data(), data.bytes.size()};
        else
            return {};
    }, source);
}

std::vector<std::byte> imageBytes(const fastgltf::Asset& asset, std::size_t index,
                                  const std::filesystem::path& directory) {
    const auto& source = asset.images.at(index).data;
    if (const auto* uri = std::get_if<fastgltf::sources::URI>(&source)) {
        const auto relative = uri->uri.fspath();
        if (!uri->uri.isLocalPath() || relative.empty() || relative.has_root_path() || uri->fileByteOffset)
            throw std::runtime_error("glTF images require an embedded image or a relative file URI");
        return readAsset(assetFile(directory / relative));
    }
    if (const auto* ref = std::get_if<fastgltf::sources::BufferView>(&source)) {
        const auto& range = asset.bufferViews.at(ref->bufferViewIndex);
        const auto bytes = sourceBytes(asset.buffers.at(range.bufferIndex).data);
        if (range.byteOffset > bytes.size() || range.byteLength > bytes.size() - range.byteOffset)
            throw std::runtime_error("glTF image exceeds its buffer view");
        const auto view = bytes.subspan(range.byteOffset, range.byteLength);
        return {view.begin(), view.end()};
    }
    const auto bytes = sourceBytes(source);
    if (bytes.empty())
        throw std::runtime_error("glTF image has no data");
    return {bytes.begin(), bytes.end()};
}

VkSamplerAddressMode wrap(fastgltf::Wrap mode) {
    using enum fastgltf::Wrap;
    if (mode == ClampToEdge) return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (mode == MirroredRepeat) return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    return VK_SAMPLER_ADDRESS_MODE_REPEAT;
}

MeshTexture texture(const fastgltf::Asset& asset, const fastgltf::TextureInfo& info) {
    const auto& entry = asset.textures.at(info.textureIndex);
    if (!entry.imageIndex)
        throw std::runtime_error("glTF texture has no core image");
    MeshTexture result;
    result.image = *entry.imageIndex;
    result.uv = info.texCoordIndex;
    if (entry.samplerIndex) {
        const auto& sampler = asset.samplers.at(*entry.samplerIndex);
        using enum fastgltf::Filter;
        const auto min = sampler.minFilter.value_or(LinearMipMapLinear);
        const auto mag = sampler.magFilter.value_or(Linear);
        result.min = min == Nearest || min == NearestMipMapNearest || min == NearestMipMapLinear ?
            VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        result.mag = mag == Nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        result.mipmaps = min != Nearest && min != Linear;
        result.mip = min == NearestMipMapNearest || min == LinearMipMapNearest ?
            VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
        result.wrapS = wrap(sampler.wrapS);
        result.wrapT = wrap(sampler.wrapT);
    }
    return result;
}
}

void loadGltfMaterials(const fastgltf::Asset& asset, const std::filesystem::path& directory, MeshGeometry& mesh) {
    mesh.materials.emplace_back();
    mesh.images.resize(asset.images.size());
    for (const auto& entry : asset.materials) {
        auto& material = mesh.materials.emplace_back();
        const auto& pbr = entry.pbrData;
        for (int i = 0; i < 4; ++i) material.base[i] = static_cast<float>(pbr.baseColorFactor[i]);
        for (int i = 0; i < 3; ++i) material.emissive[i] = static_cast<float>(entry.emissiveFactor[i]);
        material.metallic = static_cast<float>(pbr.metallicFactor);
        material.roughness = static_cast<float>(pbr.roughnessFactor);
        material.alphaCutoff = static_cast<float>(entry.alphaCutoff);
        material.doubleSided = entry.doubleSided;
        if (entry.alphaMode == fastgltf::AlphaMode::Mask) material.alpha = MeshAlphaMode::mask;
        if (entry.alphaMode == fastgltf::AlphaMode::Blend) material.alpha = MeshAlphaMode::blend;
        if (entry.normalTexture) material.normalScale = static_cast<float>(entry.normalTexture->scale);
        if (entry.occlusionTexture) material.occlusionStrength = static_cast<float>(entry.occlusionTexture->strength);
        const std::array<const fastgltf::TextureInfo*, 5> entries{
            pbr.baseColorTexture ? &*pbr.baseColorTexture : nullptr,
            pbr.metallicRoughnessTexture ? &*pbr.metallicRoughnessTexture : nullptr,
            entry.normalTexture ? &*entry.normalTexture : nullptr,
            entry.occlusionTexture ? &*entry.occlusionTexture : nullptr,
            entry.emissiveTexture ? &*entry.emissiveTexture : nullptr};
        for (std::size_t role = 0; role < entries.size(); ++role) {
            if (!entries[role]) continue;
            auto sampled = texture(asset, *entries[role]);
            auto& bytes = mesh.images.at(sampled.image);
            if (bytes.empty()) bytes = imageBytes(asset, sampled.image, directory);
            material.textures[role] = sampled;
        }
    }
}
}
