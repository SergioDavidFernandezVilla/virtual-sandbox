#include "sandbox/ExperimentPass.hpp"
#include <algorithm>

namespace vsb {
namespace {
[[noreturn]] void invalid(const Manifest& manifest, const PassSpec& pass, std::string message) {
    throw ExperimentError({displayPath(manifest.path), pass.line, std::move(message)});
}

struct Slot {
    std::string name;
    ImageResource* image = nullptr;
    GpuBuffer* buffer = nullptr;
    TextureAsset* texture = nullptr;
    bool read = false;
    bool write = false;
    bool alternate = false;
};

VkPipelineStageFlags2 pipelineStages(VkShaderStageFlags stages) {
    VkPipelineStageFlags2 result = VK_PIPELINE_STAGE_2_NONE;
    if (stages & VK_SHADER_STAGE_COMPUTE_BIT)
        result |= VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    if (stages & VK_SHADER_STAGE_VERTEX_BIT)
        result |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
    if (stages & VK_SHADER_STAGE_FRAGMENT_BIT)
        result |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    return result;
}

bool compatible(const Slot& slot, const ResourceBinding& binding) {
    if (slot.texture)
        return binding.type == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER ||
               binding.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    if (slot.image)
        return binding.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && slot.image->images[0].format == binding.format;
    return binding.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}

std::vector<Slot> passSlots(const PassSpec& pass, GpuResources& resources) {
    std::vector<Slot> slots;
    const auto add = [&](const std::string& name, bool read) {
        auto existing = std::ranges::find(slots, name, &Slot::name);
        if (!read && existing != slots.end() && existing->buffer) {
            existing->write = true;
            return;
        }
        if (const auto image = resources.images.find(name); image != resources.images.end())
            slots.push_back({name, &image->second, nullptr, nullptr, read, !read, existing != slots.end()});
        else if (const auto texture = resources.textures.find(name); texture != resources.textures.end())
            slots.push_back({name, nullptr, nullptr, texture->second.get(), true, false, false});
        else
            slots.push_back({name, nullptr, &resources.buffers.at(name), nullptr, read, !read, false});
    };
    for (const auto& input : pass.inputs)
        add(input, true);
    if (!pass.graphics) {
        for (const auto& output : pass.outputs)
            add(output, false);
    }
    return slots;
}

void bindSamplers(const Manifest& manifest, const PassSpec& pass,
    const std::vector<const ResourceBinding*>& samplers, const std::vector<const Slot*>& textures,
    std::vector<ResourceUse>& result) {
    if (samplers.empty())
        return;
    if (textures.empty() || samplers.size() > textures.size())
        invalid(manifest, pass, "Separate samplers require sampled textures");
    if (samplers.size() != textures.size()) {
        const auto* first = textures.front()->texture;
        const bool shared = samplers.size() == 1 && std::ranges::all_of(textures, [&](const Slot* slot) {
            return slot->texture->sampler == first->sampler;
        });
        if (!shared)
            invalid(manifest, pass, "Use one sampler per sampled texture or a shared sampler with identical settings");
        result.push_back({nullptr, nullptr, false, samplers.front()->binding, {}, first, VK_DESCRIPTOR_TYPE_SAMPLER});
        return;
    }

    std::vector<const Slot*> matches(samplers.size(), nullptr);
    std::vector<bool> used(textures.size());
    for (std::size_t i = 0; i < samplers.size(); ++i) {
        const auto& name = samplers[i]->name;
        for (std::size_t j = 0; j < textures.size(); ++j) {
            const auto& texture = textures[j]->name;
            if (name != texture && name != texture + "_sampler" && name != texture + "Sampler" &&
                name != "sampler_" + texture)
                continue;
            if (used[j])
                invalid(manifest, pass, "Multiple samplers name the same texture");
            used[j] = true;
            matches[i] = textures[j];
            break;
        }
    }
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < samplers.size(); ++i) {
        if (!matches[i]) {
            while (used[cursor])
                ++cursor;
            matches[i] = textures[cursor++];
        }
        result.push_back({nullptr, nullptr, false, samplers[i]->binding, {},
                          matches[i]->texture, VK_DESCRIPTOR_TYPE_SAMPLER});
    }
}
}

std::vector<ResourceUse> bindResources(const Manifest& manifest, const PassSpec& pass,
    const ShaderLayout& layout, GpuResources& resources) {
    const auto slots = passSlots(pass, resources);
    std::vector<const ResourceBinding*> bindings, samplers;
    for (const auto& binding : layout.resources)
        (binding.type == VK_DESCRIPTOR_TYPE_SAMPLER ? samplers : bindings).push_back(&binding);
    if (slots.size() != bindings.size())
        invalid(manifest, pass, "Reflected resource bindings do not match inputs and outputs");

    std::vector<std::optional<std::size_t>> mapping(slots.size());
    std::vector<bool> used(slots.size(), false);
    for (std::size_t i = 0; i < bindings.size(); ++i) {
        const auto& binding = *bindings[i];
        for (std::size_t j = 0; j < slots.size(); ++j) {
            const auto& slot = slots[j];
            const bool sameName = binding.name == slot.name && !slot.alternate;
            const bool alias = slot.image && slot.image->pingPong &&
                binding.name == slot.name + (slot.read ? "_in" : "_out");
            if (!sameName && !alias)
                continue;
            if (used[j] || !compatible(slot, binding))
                invalid(manifest, pass, "Invalid reflected resource binding for '" + binding.name + "'");
            mapping[i] = j;
            used[j] = true;
            break;
        }
    }

    std::vector<ResourceUse> result;
    std::vector<bool> separate(slots.size(), false);
    for (std::size_t i = 0; i < mapping.size(); ++i) {
        const auto& binding = *bindings[i];
        if (!mapping[i]) {
            for (std::size_t j = 0; j < slots.size(); ++j) {
                if (!used[j] && compatible(slots[j], binding)) {
                    mapping[i] = j;
                    used[j] = true;
                    break;
                }
            }
        }
        if (!mapping[i])
            invalid(manifest, pass, "No resource matches reflected binding '" + binding.name + "'");
        const auto& slot = slots[*mapping[i]];
        VkAccessFlags2 access = VK_ACCESS_2_NONE;
        if (slot.read)
            access |= slot.texture ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
        if (slot.write)
            access |= VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
        separate[*mapping[i]] = binding.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        result.push_back({slot.image, slot.buffer, slot.alternate, binding.binding,
                          {pipelineStages(binding.stages), access}, slot.texture, binding.type});
    }
    std::vector<const Slot*> sampled;
    for (std::size_t i = 0; i < slots.size(); ++i) {
        if (separate[i])
            sampled.push_back(&slots[i]);
    }
    bindSamplers(manifest, pass, samplers, sampled, result);
    return result;
}
}
