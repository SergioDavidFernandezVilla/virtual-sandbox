#include "sandbox/ExperimentPass.hpp"
#include "sandbox/SceneGpu.hpp"
#include <algorithm>
#include <cstring>

namespace vsb {
ExperimentPass::ExperimentPass(const VulkanContext& gpu, VkDescriptorPool pool, const Manifest& manifest,
    const PassSpec& spec, PassShaders shaders, ShaderLayout reflected, GpuResources& resources,
    VkExtent2D scene, const GpuMesh* mesh, const SceneGpu* sceneGpu)
    : name(spec.name), layout(std::move(reflected)), once(spec.once), gpu_(gpu), extent_(scene),
      uses_(bindResources(manifest, spec, layout, resources)), graphics_(spec.graphics), mesh_(mesh), scene_(sceneGpu) {
    writesSimulationState_ = std::ranges::any_of(spec.outputs, [&](const auto& output) {
        const auto image = resources.images.find(output);
        return resources.buffers.contains(output) || (image != resources.images.end() && image->second.pingPong);
    });
    for (const auto& output : spec.outputs) {
        const auto image = resources.images.find(output);
        if (image != resources.images.end()) {
            extent_ = image->second.images[0].extent;
            break;
        }
    }

    descriptors(pool, manifest, spec);
    if (graphics_) {
        color_ = &resources.images.at(spec.outputs.front());
        if (graphics_->depth)
            depth_ = allocateImage(gpu, cleanup_, extent_, VK_FORMAT_D32_SFLOAT,
                       VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
        pipeline_ = graphicsPipeline(gpu, pipelineLayout_, *graphics_, shaders.first,
                                     *shaders.fragment, layout, color_->images[0].format);
    } else {
        configureDispatch(manifest, spec, resources);
        DeletionQueue temporary;
        VkComputePipelineCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = shaderModule(gpu, temporary, shaders.first);
        info.stage.pName = shaders.first.entry;
        info.layout = pipelineLayout_;
        const auto result = vkCreateComputePipelines(gpu.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_);
        if (result != VK_SUCCESS && pipeline_)
            vkDestroyPipeline(gpu.device, pipeline_, nullptr);
        VK_CHECK(result);
    }
    cleanup_.push([this] { vkDestroyPipeline(gpu_.device, pipeline_, nullptr); });
}

void ExperimentPass::configureDispatch(const Manifest& manifest, const PassSpec& spec,
                                       const GpuResources& resources) {
    const auto invalid = [&](std::string message) {
        throw ExperimentError({displayPath(manifest.path), spec.line, std::move(message)});
    };

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gpu_.physical, &properties);
    const auto& limits = properties.limits;
    std::uint64_t invocations = 1;
    for (std::size_t i = 0; i < layout.local.size(); ++i) {
        if (!layout.local[i] || layout.local[i] > limits.maxComputeWorkGroupSize[i])
            invalid("Local size exceeds GPU limits");
        invocations *= layout.local[i];
        if (invocations > limits.maxComputeWorkGroupInvocations)
            invalid("Workgroup invocations exceed GPU limits");
    }

    const auto groups = [](std::uint32_t n, std::uint32_t local) { return (n - 1) / local + 1; };
    if (const auto* explicitGroups = std::get_if<std::array<std::uint32_t, 3>>(&spec.dispatch)) {
        groups_ = *explicitGroups;
    } else if (const auto* buffer = std::get_if<std::string>(&spec.dispatch)) {
        if (layout.local[1] != 1 || layout.local[2] != 1)
            invalid("Buffer dispatch requires local_size_y = local_size_z = 1");
        groups_ = {groups(resources.buffers.at(*buffer).count, layout.local[0]), 1, 1};
    } else {
        for (const auto& output : spec.outputs) {
            if (const auto image = resources.images.find(output); image != resources.images.end()) {
                const auto extent = image->second.images[0].extent;
                if (extent.width != extent_.width || extent.height != extent_.height)
                    invalid("Automatic image dispatch requires equal output image extents");
            }
        }
        groups_ = {groups(extent_.width, layout.local[0]), groups(extent_.height, layout.local[1]), 1};
    }
    for (std::size_t i = 0; i < groups_.size(); ++i) {
        if (groups_[i] > limits.maxComputeWorkGroupCount[i])
            invalid("Dispatch size exceeds GPU limits");
    }
}

void ExperimentPass::record(VkCommandBuffer commands, const Camera& camera, float time, float delta,
                            std::uint32_t frame) {
    if (params_.memory)
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, params_.memory, 0, VK_WHOLE_SIZE));
    if (camera_.memory) {
        const auto uniforms = camera.uniforms(static_cast<float>(extent_.width) / static_cast<float>(extent_.height));
        std::memcpy(camera_.data, &uniforms, sizeof(uniforms));
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, camera_.memory, 0, VK_WHOLE_SIZE));
    }
    updateDescriptors(commands);
    const auto bindPoint = graphics_ ? VK_PIPELINE_BIND_POINT_GRAPHICS : VK_PIPELINE_BIND_POINT_COMPUTE;
    vkCmdBindPipeline(commands, bindPoint, pipeline_);
    vkCmdBindDescriptorSets(commands, bindPoint, pipelineLayout_, 0, 1, &descriptor_, 0, nullptr);
    PassGlobals globals{{extent_.width, extent_.height}, time, delta, frame};
    const auto pushGlobals = [&] {
        if (layout.pushBytes)
            vkCmdPushConstants(commands, pipelineLayout_, layout.pushStages, 0, layout.pushBytes, &globals);
    };
    if (graphics_) {
        beginGraphics(commands, color_->images[color_->current], depth_.image ? &depth_ : nullptr, *graphics_);
        if (graphics_->sceneSource) {
            for (const auto* mesh : scene_->draws()) {
                pushGlobals();
                mesh->draw(commands);
                ++globals.object_index;
            }
        } else {
            pushGlobals();
            mesh_->draw(commands);
        }
        vkCmdEndRendering(commands);
    } else {
        pushGlobals();
        vkCmdDispatch(commands, groups_[0], groups_[1], groups_[2]);
    }
    for (const auto& use : uses_) {
        if (use.alternate)
            use.image->current ^= 1u;
    }
}

void ExperimentPass::preserve(const ExperimentPass& previous) {
    for (const auto& member : layout.members) {
        const auto old = std::ranges::find(previous.layout.members, member.name, &ParamMember::name);
        if (old != previous.layout.members.end() && old->kind == member.kind)
            std::memcpy(paramData(member), previous.paramData(*old), member.size);
    }
}
}
