#include "sandbox/MeshLoader.hpp"
#include "sandbox/Manifest.hpp"
#include "sandbox/GltfMaterials.hpp"
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace vsb {
namespace {
void checkRange(const fastgltf::Asset& asset, std::size_t viewIndex, std::size_t offset,
                std::size_t count, std::size_t elementBytes, bool interleaved) {
    const auto& view = asset.bufferViews.at(viewIndex);
    const auto& buffer = asset.buffers.at(view.bufferIndex);
    const auto available = std::visit([](const auto& source) -> std::size_t {
        if constexpr (requires { source.bytes.size(); })
            return source.bytes.size();
        else
            return 0;
    }, buffer.data);
    const auto stride = interleaved ? view.byteStride.value_or(elementBytes) : elementBytes;
    if (!count || !elementBytes || stride < elementBytes || view.byteOffset > available ||
        view.byteLength > available - view.byteOffset || offset > view.byteLength ||
        elementBytes > view.byteLength - offset || count - 1 > (view.byteLength - offset - elementBytes) / stride)
        throw std::runtime_error("glTF accessor exceeds its buffer view");
}

void checkAccessor(const fastgltf::Asset& asset, const fastgltf::Accessor& accessor) {
    const auto bytes = fastgltf::getElementByteSize(accessor.type, accessor.componentType);
    if (!accessor.count || !bytes || (!accessor.bufferViewIndex && !accessor.sparse))
        throw std::runtime_error("glTF accessor has no data or an invalid element type");
    if (accessor.bufferViewIndex)
        checkRange(asset, *accessor.bufferViewIndex, accessor.byteOffset, accessor.count, bytes, true);
    if (accessor.sparse) {
        const auto& sparse = *accessor.sparse;
        using Component = fastgltf::ComponentType;
        if (sparse.count > accessor.count || (sparse.indexComponentType != Component::UnsignedByte &&
            sparse.indexComponentType != Component::UnsignedShort && sparse.indexComponentType != Component::UnsignedInt))
            throw std::runtime_error("Invalid sparse glTF accessor indices");
        checkRange(asset, sparse.indicesBufferView, sparse.indicesByteOffset, sparse.count,
                   fastgltf::getComponentByteSize(sparse.indexComponentType), false);
        checkRange(asset, sparse.valuesBufferView, sparse.valuesByteOffset, sparse.count, bytes, false);
    }
}

void append(const fastgltf::Asset& asset, const fastgltf::Primitive& primitive, const glm::mat4& world,
            MeshGeometry& result) {
    if (primitive.type != fastgltf::PrimitiveType::Triangles)
        throw std::runtime_error("Only glTF triangle-list primitives are supported");
    const auto position = primitive.findAttribute("POSITION");
    if (position == primitive.attributes.end())
        throw std::runtime_error("Mesh primitive is missing POSITION");
    const auto& positions = asset.accessors.at(position->accessorIndex);
    if (positions.type != fastgltf::AccessorType::Vec3 || positions.componentType != fastgltf::ComponentType::Float)
        throw std::runtime_error("POSITION must contain float VEC3 values");
    checkAccessor(asset, positions);
    const auto begin = result.vertices.size();
    if (positions.count > std::numeric_limits<std::uint32_t>::max() - begin)
        throw std::runtime_error("Mesh has too many vertices");
    result.vertices.resize(begin + positions.count);
    const auto base = static_cast<std::uint32_t>(begin);
    fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, positions, [&](auto value, std::size_t i) {
        result.vertices[begin + i].position = glm::vec3(world * glm::vec4(value[0], value[1], value[2], 1));
    });

    const auto linear = glm::mat3(world);
    const auto determinant = glm::determinant(linear);
    const auto normalMatrix = determinant == 0 ? glm::mat3(1.0f) : glm::transpose(glm::inverse(linear));
    const auto normal = primitive.findAttribute("NORMAL");
    if (normal != primitive.attributes.end()) {
        const auto& normals = asset.accessors.at(normal->accessorIndex);
        if (normals.type != fastgltf::AccessorType::Vec3 || normals.count != positions.count)
            throw std::runtime_error("NORMAL must be VEC3 with the POSITION count");
        checkAccessor(asset, normals);
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, normals, [&](auto value, std::size_t i) {
            const auto n = normalMatrix * glm::vec3(value[0], value[1], value[2]);
            if (glm::dot(n, n) > 0)
                result.vertices[begin + i].normal = glm::normalize(n);
        });
    }
    if (const auto uv = primitive.findAttribute("TEXCOORD_0"); uv != primitive.attributes.end()) {
        const auto& coordinates = asset.accessors.at(uv->accessorIndex);
        if (coordinates.type != fastgltf::AccessorType::Vec2 || coordinates.count != positions.count)
            throw std::runtime_error("TEXCOORD_0 must be VEC2 with the POSITION count");
        checkAccessor(asset, coordinates);
        fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(asset, coordinates, [&](auto value, std::size_t i) {
            auto& vertex = result.vertices[begin + i];
            vertex.u = value[0];
            vertex.v = value[1];
        });
    }

    std::size_t materialIndex = 0;
    if (!result.materials.empty()) {
        materialIndex = primitive.materialIndex ? *primitive.materialIndex + 1 : 0;
        const auto& material = result.materials.at(materialIndex);
        for (std::size_t role = 0; role < material.textures.size(); ++role) {
            if (!material.textures[role])
                continue;
            const auto uv = primitive.findAttribute("TEXCOORD_" + std::to_string(material.textures[role]->uv));
            if (uv == primitive.attributes.end())
                throw std::runtime_error("Material texture has no matching TEXCOORD accessor");
            const auto& coordinates = asset.accessors.at(uv->accessorIndex);
            checkAccessor(asset, coordinates);
            if (coordinates.type != fastgltf::AccessorType::Vec2 || coordinates.count != positions.count)
                throw std::runtime_error("Material coordinates must have the POSITION count and type VEC2");
            fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec2>(asset, coordinates, [&](auto value, std::size_t i) {
                result.vertices[begin + i].textureUv[role] = {value[0], value[1]};
            });
        }
        if (const auto color = primitive.findAttribute("COLOR_0"); color != primitive.attributes.end()) {
            const auto& values = asset.accessors.at(color->accessorIndex);
            checkAccessor(asset, values);
            if ((values.type != fastgltf::AccessorType::Vec3 && values.type != fastgltf::AccessorType::Vec4) ||
                values.count != positions.count)
                throw std::runtime_error("COLOR_0 must be VEC3 or VEC4 with the POSITION count");
            if (values.type == fastgltf::AccessorType::Vec4)
                fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(asset, values, [&](auto value, std::size_t i) {
                    result.vertices[begin + i].color = {value[0], value[1], value[2], value[3]};
                });
            else
                fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec3>(asset, values, [&](auto value, std::size_t i) {
                    result.vertices[begin + i].color = {value[0], value[1], value[2], 1};
                });
        }
        const auto tangent = primitive.findAttribute("TANGENT");
        if (tangent != primitive.attributes.end() && material.textures[2] && material.textures[2]->uv == 0) {
            const auto& values = asset.accessors.at(tangent->accessorIndex);
            checkAccessor(asset, values);
            if (values.type != fastgltf::AccessorType::Vec4 || values.count != positions.count)
                throw std::runtime_error("TANGENT must have the POSITION count and type VEC4");
            fastgltf::iterateAccessorWithIndex<fastgltf::math::fvec4>(asset, values, [&](auto value, std::size_t i) {
                const auto xyz = linear * glm::vec3(value[0], value[1], value[2]);
                result.vertices[begin + i].tangent = glm::vec4(xyz, value[3] * (determinant < 0 ? -1.0f : 1.0f));
            });
        }
    }

    const auto indexStart = result.indices.size();
    const auto index = [&](std::uint32_t i) {
        if (i >= positions.count)
            throw std::runtime_error("Mesh index exceeds its POSITION accessor");
        result.indices.push_back(base + i);
    };
    if (primitive.indicesAccessor) {
        const auto& indices = asset.accessors.at(*primitive.indicesAccessor);
        using Component = fastgltf::ComponentType;
        if (indices.type != fastgltf::AccessorType::Scalar ||
            (indices.componentType != Component::UnsignedByte && indices.componentType != Component::UnsignedShort &&
             indices.componentType != Component::UnsignedInt))
            throw std::runtime_error("Indices must be unsigned scalars");
        checkAccessor(asset, indices);
        for (const auto value : fastgltf::iterateAccessor<std::uint32_t>(asset, indices))
            index(value);
    } else {
        for (std::size_t i = 0; i < positions.count; ++i)
            index(static_cast<std::uint32_t>(i));
    }
    if ((result.indices.size() - indexStart) % 3 != 0)
        throw std::runtime_error("Triangle index count must be divisible by three");
    if (determinant < 0) {
        for (std::size_t i = indexStart; i < result.indices.size(); i += 3)
            std::swap(result.indices[i + 1], result.indices[i + 2]);
    }
    if (normal == primitive.attributes.end()) {
        std::vector<glm::vec3> accumulated(positions.count, glm::vec3(0));
        for (std::size_t i = indexStart; i < result.indices.size(); i += 3) {
            const auto a = result.indices[i], b = result.indices[i + 1], c = result.indices[i + 2];
            const auto area = glm::cross(result.vertices[b].position - result.vertices[a].position,
                                         result.vertices[c].position - result.vertices[a].position);
            for (const auto vertex : {a, b, c})
                accumulated[vertex - base] += area;
        }
        for (std::size_t i = 0; i < accumulated.size(); ++i) {
            if (glm::dot(accumulated[i], accumulated[i]) > 0)
                result.vertices[begin + i].normal = glm::normalize(accumulated[i]);
        }
    }
    if (!result.materials.empty()) {
        glm::vec3 center(0);
        for (std::size_t i = begin; i < result.vertices.size(); ++i)
            center += result.vertices[i].position;
        center /= static_cast<float>(positions.count);
        result.primitives.push_back({static_cast<std::uint32_t>(indexStart),
            static_cast<std::uint32_t>(result.indices.size() - indexStart), materialIndex, center});
    }
}

void appendScene(const fastgltf::Asset& asset, MeshGeometry& result) {
    struct Pending {
        std::size_t index;
        fastgltf::math::fmat4x4 parent;
    };
    std::vector<Pending> pending;
    for (const auto root : asset.scenes.at(asset.defaultScene.value_or(0)).nodeIndices)
        pending.push_back({root, fastgltf::math::fmat4x4{}});
    std::vector<bool> visited(asset.nodes.size());
    while (!pending.empty()) {
        const auto next = pending.back();
        pending.pop_back();
        const auto& node = asset.nodes.at(next.index);
        if (visited[next.index])
            throw std::runtime_error("glTF scene contains a cycle or a node with multiple parents");
        visited[next.index] = true;
        const auto matrix = fastgltf::getTransformMatrix(node, next.parent);
        if (node.meshIndex) {
            glm::mat4 world(1.0f);
            for (std::uint32_t c = 0; c < 4; ++c)
                for (std::uint32_t r = 0; r < 4; ++r)
                    world[c][r] = matrix[c][r];
            for (const auto& primitive : asset.meshes.at(*node.meshIndex).primitives)
                append(asset, primitive, world, result);
        }
        for (const auto child : node.children)
            pending.push_back({child, matrix});
    }
}
}

MeshGeometry loadMesh(const std::filesystem::path& path, bool materials) {
    try {
        auto data = fastgltf::GltfDataBuffer::FromPath(path);
        if (data.error() != fastgltf::Error::None)
            throw std::runtime_error(std::string(fastgltf::getErrorMessage(data.error())));
        fastgltf::Parser parser;
        using enum fastgltf::Category;
        auto categories = Accessors | Buffers | BufferViews | Meshes | Nodes | Scenes;
        if (materials)
            categories |= Materials | Textures | Images | Samplers;
        auto gltf = parser.loadGltf(data.get(), path.parent_path().empty() ? "." : path.parent_path(),
            fastgltf::Options::LoadExternalBuffers, categories);
        if (gltf.error() != fastgltf::Error::None)
            throw std::runtime_error(std::string(fastgltf::getErrorMessage(gltf.error())));
        const auto& asset = gltf.get();
        MeshGeometry result;
        if (materials) loadGltfMaterials(asset, path.parent_path(), result);
        if (asset.scenes.empty()) {
            for (const auto& mesh : asset.meshes)
                for (const auto& primitive : mesh.primitives)
                    append(asset, primitive, glm::mat4(1.0f), result);
        } else {
            appendScene(asset, result);
        }
        if (result.indices.empty() || result.indices.size() > std::numeric_limits<std::uint32_t>::max())
            throw std::runtime_error("Mesh has no drawable triangles or has too many indices");
        return result;
    } catch (const std::exception& error) {
        throw ExperimentError({displayPath(path), 0, error.what()});
    }
}
}
