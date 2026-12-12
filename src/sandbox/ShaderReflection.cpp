#include "sandbox/ShaderReflection.hpp"
#include "sandbox/SceneGpu.hpp"
#include <spirv_reflect.h>
#include <algorithm>
#include <memory>
#include <string_view>

namespace vsb {
namespace {
[[noreturn]] void invalid(const PassSpec& pass, std::string message) {
    throw ExperimentError({displayPath(pass.shader), 0, std::move(message)});
}

std::string name(const char* text) {
    return text ? text : "";
}

ParamKind paramKind(const SpvReflectBlockVariable& member, const PassSpec& pass) {
    const auto flags = member.type_description->type_flags;
    const auto components = member.numeric.vector.component_count;
    if (!member.array.dims_count && !member.member_count) {
        if ((flags & SPV_REFLECT_TYPE_FLAG_BOOL) && !components)
            return ParamKind::boolean;
        if (member.numeric.scalar.width == 32) {
            if (flags & SPV_REFLECT_TYPE_FLAG_FLOAT) {
                switch (components) {
                case 0: return ParamKind::floating;
                case 2: return ParamKind::vec2;
                case 3: return ParamKind::vec3;
                case 4: return ParamKind::vec4;
                default: break;
                }
            } else if ((flags & SPV_REFLECT_TYPE_FLAG_INT) && !components) {
                // Compilers lower logical bool to a 32-bit integer in uniform storage.
                const auto value = pass.params.find(name(member.name));
                if (value != pass.params.end() && std::holds_alternative<bool>(value->second))
                    return ParamKind::boolean;
                return member.numeric.scalar.signedness ? ParamKind::integer : ParamKind::unsignedInteger;
            }
        }
    }
    invalid(pass, "Unsupported Params member '" + name(member.name) + "'");
}

bool namedBlock(const SpvReflectBlockVariable& block, const char* variable, std::string_view expected) {
    if (name(variable) == expected || name(block.name) == expected)
        return true;
    if (!block.type_description || !block.type_description->type_name)
        return false;
    const std::string_view type = block.type_description->type_name;
    // Slang appends the generated memory layout to the SPIR-V struct name.
    return type.starts_with(expected) && (type.substr(expected.size()).empty() ||
           type.substr(expected.size()) == "_std140" || type.substr(expected.size()) == "_std430");
}

void readParams(ShaderLayout& result, const SpvReflectDescriptorBinding& binding, const PassSpec& pass,
                VkShaderStageFlags stage) {
    const auto& block = binding.block;
    if (result.paramBinding || !namedBlock(block, binding.name, "Params") || !block.padded_size)
        invalid(pass, "Only one Params uniform block is supported");
    result.paramBinding = UniformBinding{binding.binding, stage};
    result.paramBytes = block.padded_size;
    for (std::uint32_t i = 0; i < block.member_count; ++i) {
        const auto& member = block.members[i];
        if (!member.name || member.offset + member.size > result.paramBytes)
            invalid(pass, "Invalid reflected Params member");
        const auto kind = paramKind(member, pass);
        const std::uint32_t bytes = kind == ParamKind::vec4 ? 16u : kind == ParamKind::vec3 ? 12u :
                                    kind == ParamKind::vec2 ? 8u : 4u;
        if (bytes > member.size || member.offset + bytes > result.paramBytes)
            invalid(pass, "Invalid byte size for Params member '" + name(member.name) + "'");
        result.members.push_back({member.name, kind, member.offset, bytes});
    }
}

void readGlobals(ShaderLayout& result, const SpvReflectBlockVariable& block, const PassSpec& pass) {
    constexpr std::array<std::string_view, 4> fields{"resolution", "time", "delta_time", "frame"};
    constexpr std::array<std::uint32_t, 4> offsets{0, 8, 12, 16};
    if (!namedBlock(block, nullptr, "Globals") || block.offset != 0 ||
        block.size < 20 || block.size > 32 || block.size % 4 || block.member_count < fields.size())
        invalid(pass, "Push constants must follow the Globals layout");
    for (std::size_t i = 0; i < fields.size(); ++i) {
        const auto& member = block.members[i];
        const auto flags = member.type_description->type_flags;
        const bool floating = i == 1 || i == 2;
        const bool typeMatches = floating ? (flags & SPV_REFLECT_TYPE_FLAG_FLOAT) != 0 :
            (flags & SPV_REFLECT_TYPE_FLAG_INT) && !member.numeric.scalar.signedness;
        if (name(member.name) != fields[i] || member.offset != offsets[i] || !typeMatches ||
            member.numeric.scalar.width != 32 || member.array.dims_count ||
            member.numeric.vector.component_count != (i == 0 ? 2u : 0u))
            invalid(pass, "Globals." + std::string(fields[i]) + " has an incompatible type or offset");
    }
    result.pushBytes = block.size;
}

void readCamera(ShaderLayout& result, const SpvReflectDescriptorBinding& binding, const PassSpec& pass,
                VkShaderStageFlags stage) {
    const auto& block = binding.block;
    constexpr std::array<std::string_view, 6> names{
        "view", "proj", "view_proj", "inv_view_proj", "position_fov", "forward_near"};
    constexpr std::array<std::uint32_t, 6> offsets{0, 64, 128, 192, 256, 272};
    if (result.cameraBinding || block.padded_size != sizeof(CameraUBO) || block.member_count != names.size())
        invalid(pass, "Camera requires the 288-byte std140 layout");
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto& member = block.members[i];
        const auto type = member.type_description->type_flags;
        const bool matrix = i < 4;
        // Slang represents column-major HLSL matrices as transposed SPIR-V types.
        const bool rowMajor = (member.decoration_flags & SPV_REFLECT_DECORATION_ROW_MAJOR) != 0;
        if (name(member.name) != names[i] || member.offset != offsets[i] || member.array.dims_count ||
            member.numeric.scalar.width != 32 || !(type & SPV_REFLECT_TYPE_FLAG_FLOAT) ||
            (matrix ? (member.numeric.matrix.column_count != 4 || member.numeric.matrix.row_count != 4 ||
                       member.numeric.matrix.stride != 16 ||
                       rowMajor != (pass.shader.extension() == ".slang"))
                    : member.numeric.vector.component_count != 4))
            invalid(pass, "Camera." + std::string(names[i]) + " has an incompatible type or offset");
    }
    result.cameraBinding = UniformBinding{binding.binding, stage};
}

VkFormat imageFormat(const SpvReflectDescriptorBinding& binding, const PassSpec& pass) {
    if (binding.image.dim == SpvDim2D && !binding.image.arrayed && !binding.image.ms) {
        switch (binding.image.image_format) {
        case SpvImageFormatR32f: return VK_FORMAT_R32_SFLOAT;
        case SpvImageFormatRgba8: return VK_FORMAT_R8G8B8A8_UNORM;
        case SpvImageFormatRgba16f: return VK_FORMAT_R16G16B16A16_SFLOAT;
        default: break;
        }
    }
    invalid(pass, "Storage images must be non-array 2D rgba8, rgba16f or r32f");
}
}

ShaderLayout reflectShader(const ShaderBinary& shader, const PassSpec& sourcePass) {
    auto pass = sourcePass;
    pass.shader = shader.source;
    SpvReflectShaderModule module{};
    if (spvReflectCreateShaderModule(shader.words.size() * sizeof(std::uint32_t), shader.words.data(), &module) !=
        SPV_REFLECT_RESULT_SUCCESS)
        invalid(pass, "SPIRV-Reflect could not read the shader");
    const std::unique_ptr<SpvReflectShaderModule, decltype(&spvReflectDestroyShaderModule)>
        cleanup(&module, spvReflectDestroyShaderModule);
    const auto* entry = spvReflectGetEntryPoint(&module, shader.entry);
    const VkShaderStageFlags stage = shader.stage == ShaderStage::vertex ? VK_SHADER_STAGE_VERTEX_BIT :
                       shader.stage == ShaderStage::fragment ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT;
    const auto model = shader.stage == ShaderStage::vertex ? SpvExecutionModelVertex :
                       shader.stage == ShaderStage::fragment ? SpvExecutionModelFragment : SpvExecutionModelGLCompute;
    if (!entry || entry->spirv_execution_model != model)
        invalid(pass, "Missing entry point for shader stage");

    ShaderLayout result;
    if (shader.stage == ShaderStage::vertex) {
        for (std::uint32_t i = 0; i < entry->input_variable_count; ++i) {
            const auto& input = *entry->input_variables[i];
            if (!(input.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN))
                result.vertexInputs.push_back({input.location, 0, static_cast<VkFormat>(input.format), 0});
        }
    }
    if (shader.stage == ShaderStage::compute) {
        result.local = {entry->local_size.x, entry->local_size.y, entry->local_size.z};
        if (std::ranges::any_of(result.local, [](auto value) { return value == 0; })) {
            if (!pass.workgroup)
                invalid(pass, "Missing local_size in shader and workgroup_size in TOML");
            result.local = *pass.workgroup;
        } else if (pass.workgroup && *pass.workgroup != result.local) {
            invalid(pass, "workgroup_size differs from the reflected shader local_size");
        }
        if (std::holds_alternative<std::monostate>(pass.dispatch) && result.local[2] != 1)
            invalid(pass, "A 2D pass requires local_size_z = 1");
    }

    if (module.push_constant_block_count > 1)
        invalid(pass, "Expected at most one Globals push constant block");
    if (module.push_constant_block_count) {
        readGlobals(result, module.push_constant_blocks[0], pass);
        result.pushStages = stage;
    }

    for (std::uint32_t i = 0; i < module.descriptor_binding_count; ++i) {
        const auto& binding = module.descriptor_bindings[i];
        if (binding.set == 1 && pass.graphics && pass.graphics->sceneSource &&
            stage == VK_SHADER_STAGE_FRAGMENT_BIT && binding.count == 1 && !binding.array.dims_count) {
            const bool uniform = binding.binding == 5 &&
                binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER &&
                namedBlock(binding.block, binding.name, "GltfMaterial") && binding.block.padded_size == 64;
            const bool texture = binding.binding < 5 &&
                binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER &&
                binding.image.dim == SpvDim2D && !binding.image.arrayed && !binding.image.ms;
            if (!uniform && !texture)
                invalid(pass, "Invalid glTF material descriptor");
            result.materialBindings |= 1u << binding.binding;
            continue;
        }
        if (binding.set != 0 || binding.count != 1 || binding.array.dims_count)
            invalid(pass, "Use set 0 with individual descriptors");
        if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
            if (namedBlock(binding.block, binding.name, "Camera"))
                readCamera(result, binding, pass, stage);
            else if (namedBlock(binding.block, binding.name, "SceneLights")) {
                if (result.sceneLightsBinding || binding.block.padded_size != sizeof(GpuSceneLights))
                    invalid(pass, "SceneLights requires the 384-byte std140 layout");
                result.sceneLightsBinding = UniformBinding{binding.binding, stage};
            } else {
                readParams(result, binding, pass, stage);
            }
        } else if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE) {
            result.resources.push_back({name(binding.name), binding.binding, imageFormat(binding, pass),
                                        VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, stage});
        } else if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
            if (namedBlock(binding.block, binding.name, "ScenePbr")) {
                if (result.scenePbrBinding)
                    invalid(pass, "Only one ScenePbr block is supported");
                result.scenePbrBinding = UniformBinding{binding.binding, stage};
            } else if (namedBlock(binding.block, binding.name, "SceneObjects")) {
                if (result.sceneObjectsBinding)
                    invalid(pass, "Only one SceneObjects block is supported");
                result.sceneObjectsBinding = UniformBinding{binding.binding, stage};
            } else {
                result.resources.push_back({name(binding.name), binding.binding, VK_FORMAT_UNDEFINED,
                                            VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, stage});
            }
        } else if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
                   binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                   binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER) {
            if (binding.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER &&
                ((binding.image.dim != SpvDim2D && binding.image.dim != SpvDimCube) || binding.image.arrayed || binding.image.ms))
                invalid(pass, "Sampled textures must be individual 2D or cube images");
            result.resources.push_back({name(binding.name), binding.binding, VK_FORMAT_UNDEFINED,
                                       static_cast<VkDescriptorType>(binding.descriptor_type), stage, binding.image.dim == SpvDimCube});
        } else {
            invalid(pass, "Unsupported shader descriptor");
        }
    }

    std::ranges::sort(result.resources, {}, &ResourceBinding::binding);
    return result;
}

ShaderLayout mergeLayouts(ShaderLayout vertex, const ShaderLayout& fragment, const PassSpec& sourcePass) {
    auto pass = sourcePass;
    pass.shader = sourcePass.graphics->fragment;
    if (vertex.paramBinding && fragment.paramBinding &&
        (vertex.paramBytes != fragment.paramBytes || vertex.members != fragment.members))
        invalid(pass, "Params layouts disagree between graphics stages");
    const auto mergeUniform = [&](auto& first, const auto& second) {
        if (!second)
            return;
        if (!first)
            first = second;
        else if (first->binding == second->binding)
            first->stages |= second->stages;
        else
            invalid(pass, "Uniform bindings disagree between graphics stages");
    };
    if (!vertex.paramBinding && fragment.paramBinding) {
        vertex.members = fragment.members;
        vertex.paramBytes = fragment.paramBytes;
    }
    mergeUniform(vertex.paramBinding, fragment.paramBinding);
    mergeUniform(vertex.cameraBinding, fragment.cameraBinding);
    mergeUniform(vertex.sceneObjectsBinding, fragment.sceneObjectsBinding);
    mergeUniform(vertex.sceneLightsBinding, fragment.sceneLightsBinding);
    mergeUniform(vertex.scenePbrBinding, fragment.scenePbrBinding);
    vertex.materialBindings |= fragment.materialBindings;
    for (const auto& binding : fragment.resources) {
        const auto match = std::ranges::find(vertex.resources, binding.binding, &ResourceBinding::binding);
        if (match == vertex.resources.end())
            vertex.resources.push_back(binding);
        else if (match->type != binding.type || match->format != binding.format || match->cube != binding.cube)
            invalid(pass, "Storage bindings disagree between graphics stages");
        else {
            if (match->name != binding.name)
                match->name.clear();
            match->stages |= binding.stages;
        }
    }
    vertex.pushBytes = std::max(vertex.pushBytes, fragment.pushBytes);
    vertex.pushStages |= fragment.pushStages;
    std::ranges::sort(vertex.resources, {}, &ResourceBinding::binding);
    return vertex;
}
}
