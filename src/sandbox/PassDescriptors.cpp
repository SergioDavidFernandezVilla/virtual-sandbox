#include "sandbox/ExperimentPass.hpp"
#include "sandbox/SceneGpu.hpp"
#include <set>

namespace vsb {
ExperimentPass::Uniform ExperimentPass::uniform(VkDeviceSize bytes) {
    VkBufferCreateInfo buffer{};
    buffer.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    buffer.size = bytes;
    buffer.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    memory.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    Uniform result;
    result.bytes = bytes;
    VmaAllocationInfo mapped{};
    VK_CHECK(vmaCreateBuffer(gpu_.allocator, &buffer, &memory, &result.buffer, &result.memory, &mapped));
    cleanup_.push([allocator = gpu_.allocator, result] { vmaDestroyBuffer(allocator, result.buffer, result.memory); });
    result.data = static_cast<std::byte*>(mapped.pMappedData);
    return result;
}

void ExperimentPass::descriptors(VkDescriptorPool pool, const Manifest& manifest, const PassSpec& spec) {
    const auto invalid = [&](std::string message) {
        throw ExperimentError({displayPath(manifest.path), spec.line, std::move(message)});
    };

    std::vector<VkDescriptorSetLayoutBinding> bindings;
    std::set<std::uint32_t> used;
    const auto add = [&](std::uint32_t binding, VkDescriptorType type, VkShaderStageFlags stages) {
        if (!used.insert(binding).second)
            invalid("Reflected descriptor binding collision");
        bindings.push_back({binding, type, 1, stages, nullptr});
    };
    for (const auto& binding : layout.resources)
        add(binding.binding, binding.type, binding.stages);
    if (layout.paramBinding)
        add(layout.paramBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, layout.paramBinding->stages);
    if (layout.cameraBinding)
        add(layout.cameraBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, layout.cameraBinding->stages);

    if (layout.scenePbrBinding)
        add(layout.scenePbrBinding->binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, layout.scenePbrBinding->stages);
    if (layout.sceneObjectsBinding)
        add(layout.sceneObjectsBinding->binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, layout.sceneObjectsBinding->stages);
    if (layout.sceneLightsBinding)
        add(layout.sceneLightsBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, layout.sceneLightsBinding->stages);

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gpu_.physical, &properties);
    const auto& limits = properties.limits;
    if (layout.paramBytes > limits.maxUniformBufferRange)
        invalid("Params exceeds maxUniformBufferRange");
    const auto count = [&](VkDescriptorType type, VkShaderStageFlags stages) {
        std::uint32_t result = 0;
        for (const auto& binding : bindings) {
            if (binding.descriptorType == type && (binding.stageFlags & stages))
                ++result;
        }
        return result;
    };
    const auto sampled = [&](VkShaderStageFlags stages) {
        return count(VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, stages) + count(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, stages);
    };
    const auto samplers = [&](VkShaderStageFlags stages) {
        return count(VK_DESCRIPTOR_TYPE_SAMPLER, stages) + count(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, stages);
    };
    if (count(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_SHADER_STAGE_ALL) > limits.maxDescriptorSetStorageImages ||
        count(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_SHADER_STAGE_ALL) > limits.maxDescriptorSetStorageBuffers ||
        sampled(VK_SHADER_STAGE_ALL) > limits.maxDescriptorSetSampledImages ||
        samplers(VK_SHADER_STAGE_ALL) > limits.maxDescriptorSetSamplers)
        invalid("Descriptor set exceeds GPU limits");
    for (const auto stage : {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_COMPUTE_BIT}) {
        const auto images = count(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, stage);
        const auto buffers = count(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, stage);
        const auto uniforms = count(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, stage);
        if (images > limits.maxPerStageDescriptorStorageImages || buffers > limits.maxPerStageDescriptorStorageBuffers ||
            sampled(stage) > limits.maxPerStageDescriptorSampledImages ||
            samplers(stage) > limits.maxPerStageDescriptorSamplers ||
            images + buffers + uniforms + sampled(stage) > limits.maxPerStageResources)
            invalid("Descriptor stage exceeds GPU limits");
    }

    VkDescriptorSetLayoutCreateInfo setInfo{};
    setInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    setInfo.bindingCount = static_cast<std::uint32_t>(bindings.size());
    setInfo.pBindings = bindings.data();
    VkDescriptorSetLayout setLayout = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorSetLayout(gpu_.device, &setInfo, nullptr, &setLayout));
    cleanup_.push([device = gpu_.device, setLayout] { vkDestroyDescriptorSetLayout(device, setLayout, nullptr); });

    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool;
    allocate.descriptorSetCount = 1;
    sceneLayout_ = setLayout;
    allocate.pSetLayouts = &setLayout;
    VK_CHECK(vkAllocateDescriptorSets(gpu_.device, &allocate, &descriptor_));

    VkPushConstantRange push{layout.pushStages, 0, layout.pushBytes};
    VkPipelineLayoutCreateInfo pipelineLayout{};
    pipelineLayout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    std::array<VkDescriptorSetLayout, 2> setLayouts{setLayout, VK_NULL_HANDLE};
    if (layout.materialBindings) {
        if (!scene_ || !scene_->materialLayout())
            invalid("glTF material descriptors require pbr_environment");
        setLayouts[1] = scene_->materialLayout();
    }
    pipelineLayout.setLayoutCount = layout.materialBindings ? 2 : 1;
    pipelineLayout.pSetLayouts = setLayouts.data();
    pipelineLayout.pushConstantRangeCount = layout.pushBytes ? 1u : 0u;
    pipelineLayout.pPushConstantRanges = layout.pushBytes ? &push : nullptr;
    VK_CHECK(vkCreatePipelineLayout(gpu_.device, &pipelineLayout, nullptr, &pipelineLayout_));
    cleanup_.push([this] { vkDestroyPipelineLayout(gpu_.device, pipelineLayout_, nullptr); });

    if (layout.paramBinding)
        params_ = uniform(layout.paramBytes);
    if (layout.cameraBinding)
        camera_ = uniform(sizeof(CameraUBO));
    initializeParams(spec, manifest, layout, params_.data);
}

void ExperimentPass::updateDescriptors() {
    const auto writeAt = [this](std::uint32_t binding, VkDescriptorType type) {
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptor_;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = type;
        return write;
    };
    // Each set belongs to one pass. The previous experiment submission has
    // completed before recording, so ping-pong bindings can change in place.
    std::vector<VkDescriptorImageInfo> images;
    std::vector<VkDescriptorBufferInfo> buffers;
    std::vector<VkWriteDescriptorSet> writes;
    images.reserve(uses_.size());
    buffers.reserve(uses_.size() + 5);
    writes.reserve(uses_.size() + 5);
    const auto bufferWrite = [&](std::uint32_t binding, VkDescriptorType type, VkBuffer buffer, VkDeviceSize bytes) {
        buffers.push_back({buffer, 0, bytes});
        auto write = writeAt(binding, type);
        write.pBufferInfo = &buffers.back();
        writes.push_back(write);
    };

    for (const auto& use : uses_) {
        if (use.buffer) {
            bufferWrite(use.binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, use.buffer->handle, use.buffer->bytes);
        } else {
            VkDescriptorImageInfo image{};
            if (use.descriptor == VK_DESCRIPTOR_TYPE_SAMPLER || use.descriptor == VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER)
                image.sampler = use.sampler;
            if (use.descriptor != VK_DESCRIPTOR_TYPE_SAMPLER) {
                if (use.image) {
                    const auto index = use.image->current ^ static_cast<std::uint32_t>(use.alternate);
                    const auto& target = use.image->images[index];
                    image.imageView = target.view;
                    image.imageLayout = target.layout;
                } else {
                    image.imageView = use.texture->view;
                    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                }
            }
            images.push_back(image);
            auto write = writeAt(use.binding, use.descriptor);
            write.pImageInfo = &images.back();
            writes.push_back(write);
        }
    }
    if (layout.paramBinding)
        bufferWrite(layout.paramBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, params_.buffer, params_.bytes);
    if (layout.cameraBinding)
        bufferWrite(layout.cameraBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, camera_.buffer, camera_.bytes);
    if (layout.scenePbrBinding) {
        const auto buffer = scene_->pbr();
        bufferWrite(layout.scenePbrBinding->binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, buffer.buffer, buffer.range);
    }
    if (layout.sceneObjectsBinding) {
        const auto buffer = scene_->objects();
        bufferWrite(layout.sceneObjectsBinding->binding, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, buffer.buffer, buffer.range);
    }
    if (layout.sceneLightsBinding) {
        const auto buffer = scene_->lights();
        bufferWrite(layout.sceneLightsBinding->binding, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, buffer.buffer, buffer.range);
    }
    if (!writes.empty())
        vkUpdateDescriptorSets(gpu_.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
}
}
