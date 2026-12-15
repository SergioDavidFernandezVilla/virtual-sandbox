#include "sandbox/ExperimentPass.hpp"
#include "sandbox/Render2DPass.hpp"
#include "sandbox/SceneGpu.hpp"
#include <algorithm>
#include <cstring>

namespace vsb {
ExperimentPass::ExperimentPass(const VulkanContext& gpu, VkDescriptorPool pool, const Manifest& manifest,
    const PassSpec& spec, PassShaders shaders, ShaderLayout reflected, GpuResources& resources,
    VkExtent2D scene, const GpuMesh* mesh, const SceneGpu* sceneGpu, SceneDocument* document)
    : name(spec.name), layout(std::move(reflected)), once(spec.once), training(spec.training), gpu_(gpu), extent_(scene),
      graphics_(spec.graphics), mesh_(mesh), scene_(sceneGpu) {
    if (spec.render2D) {
        render2D_ = std::make_unique<Render2DPass>(gpu, manifest, spec, shaders, resources, *document);
        return;
    }
    uses_ = bindResources(manifest, spec, layout, resources);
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
        const auto invalid = [&](std::string message) {
            throw ExperimentError({displayPath(manifest.path), spec.line, std::move(message)});
        };
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(gpu.physical, &properties);
        if (spec.outputs.size() > properties.limits.maxColorAttachments)
            invalid("Graphics outputs exceed the GPU color attachment limit");
        if (!graphics_->depthTarget.empty()) {
            depthAttachment_ = &resources.images.at(graphics_->depthTarget).images[0];
            if (spec.outputs.empty())
                extent_ = depthAttachment_->extent;
            if (depthAttachment_->extent.width != extent_.width || depthAttachment_->extent.height != extent_.height)
                invalid("Color and depth attachments must have equal dimensions");
        }
        std::vector<VkFormat> formats;
        for (const auto& output : spec.outputs) {
            auto& color = resources.images.at(output);
            const auto& image = color.images[0];
            if (image.extent.width != extent_.width || image.extent.height != extent_.height)
                invalid("Graphics color attachments must have equal dimensions");
            colors_.push_back(&color);
            formats.push_back(image.format);
        }
        if (graphics_->depth && !depthAttachment_) {
            depth_ = allocateImage(gpu, cleanup_, extent_, VK_FORMAT_D32_SFLOAT,
                       VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
            depthAttachment_ = &depth_;
        }
        pipeline_ = graphicsPipeline(gpu, pipelineLayout_, *graphics_, shaders.first,
                                     *shaders.fragment, layout, formats);
        cleanup_.push([this] { vkDestroyPipeline(gpu_.device, pipeline_, nullptr); });
        if (layout.materialBindings && !formats.empty()) {
            auto transparent = *graphics_;
            transparent.transparent = true;
            transparentPipeline_ = graphicsPipeline(gpu, pipelineLayout_, transparent, shaders.first,
                                                      *shaders.fragment, layout, formats, true);
            cleanup_.push([this] { vkDestroyPipeline(gpu_.device, transparentPipeline_, nullptr); });
        }
        if (shaders.skyVertex) {
            auto sky = *graphics_;
            sky.skybox = true;
            sky.cull = CullMode::none;
            skyPipeline_ = graphicsPipeline(gpu, pipelineLayout_, sky, *shaders.skyVertex,
                                            *shaders.skyFragment, {}, formats);
            cleanup_.push([this] { vkDestroyPipeline(gpu_.device, skyPipeline_, nullptr); });
        }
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
        cleanup_.push([this] { vkDestroyPipeline(gpu_.device, pipeline_, nullptr); });
    }
}

ExperimentPass::~ExperimentPass() = default;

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

void ExperimentPass::record(VkCommandBuffer commands, const Camera& camera, const Camera2D& view2D, float time, float delta,
                            std::uint32_t frame, bool replay) {
    if (render2D_) {
        render2D_->record(commands, view2D);
        return;
    }
    if (params_.memory)
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, params_.memory, 0, VK_WHOLE_SIZE));
    if (camera_.memory) {
        const auto uniforms = camera.uniforms(static_cast<float>(extent_.width) / static_cast<float>(extent_.height));
        std::memcpy(camera_.data, &uniforms, sizeof(uniforms));
        VK_CHECK(vmaFlushAllocation(gpu_.allocator, camera_.memory, 0, VK_WHOLE_SIZE));
    }
    if (!replay) updateDescriptors();
    const auto bindPoint = graphics_ ? VK_PIPELINE_BIND_POINT_GRAPHICS : VK_PIPELINE_BIND_POINT_COMPUTE;
    vkCmdBindPipeline(commands, bindPoint, pipeline_);
    vkCmdBindDescriptorSets(commands, bindPoint, pipelineLayout_, 0, 1, &descriptor_, 0, nullptr);
    PassGlobals globals{{extent_.width, extent_.height}, time, delta, frame};
    const auto pushGlobals = [&] {
        if (layout.pushBytes)
            vkCmdPushConstants(commands, pipelineLayout_, layout.pushStages, 0, layout.pushBytes, &globals);
    };
    if (graphics_) {
        if (layout.materialBindings && !scene_->surfaces.empty()) depthAttachment_->preserveDepth = true;
        beginGraphics(commands, colors_, depthAttachment_, *graphics_, extent_);
        if (skyPipeline_) {
            vkCmdBindPipeline(commands, bindPoint, skyPipeline_);
            vkCmdDraw(commands, 3, 1, 0, 0);
            vkCmdBindPipeline(commands, bindPoint, pipeline_);
        }
        if (layout.materialBindings) {
            std::vector<const PbrDraw*> blended;
            const auto draw = [&](const PbrDraw& item) {
                vkCmdBindDescriptorSets(commands, bindPoint, pipelineLayout_, 1, 1, &item.material, 0, nullptr);
                globals.object_index = item.object;
                pushGlobals();
                item.mesh->draw(commands, *item.primitive);
            };
            for (const auto& item : scene_->pbrDraws()) {
                if (item.alpha != MeshAlphaMode::blend)
                    draw(item);
                else if (transparentPipeline_)
                    blended.push_back(&item);
            }
            if (!scene_->surfaces.empty()) {
                // Some drivers defer timestamps inside dynamic rendering until EndRendering.
                auto* mask = colors_.empty() ? nullptr : scene_->selectionMask;
                const auto split = [&](bool start) {
                    vkCmdEndRendering(commands);
                    VkMemoryBarrier2 barrier{};
                    barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
                    barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
                    barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
                    barrier.dstAccessMask = barrier.srcAccessMask | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
                    VkDependencyInfo dep{};
                    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                    dep.memoryBarrierCount = 1;
                    dep.pMemoryBarriers = &barrier;
                    vkCmdPipelineBarrier2(commands, &dep);
                    if (surfaceTiming) surfaceTiming(start);
                    if (mask && start) {
                        transition(commands, mask->image, mask->layout, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                        mask->layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                    }
                    beginGraphics(commands, colors_, depthAttachment_, *graphics_, extent_, true, start ? mask : nullptr);
                };
                if (surfaceTiming || mask) split(true);
                recordSurface(commands, mask ? scene_->selectedSurface : std::string{});
                if ((surfaceTiming || mask) && !blended.empty()) split(false);
                vkCmdBindDescriptorSets(commands, bindPoint, pipelineLayout_, 0, 1, &descriptor_, 0, nullptr);
            }
            if (!blended.empty()) {
                const auto view = camera.uniforms(static_cast<float>(extent_.width) / static_cast<float>(extent_.height)).view;
                std::stable_sort(blended.begin(), blended.end(), [&](const PbrDraw* a, const PbrDraw* b) {
                    return (view * glm::vec4(a->center, 1)).z < (view * glm::vec4(b->center, 1)).z;
                });
                vkCmdBindPipeline(commands, bindPoint, transparentPipeline_);
                for (const auto* item : blended)
                    draw(*item);
            }
        } else if (graphics_->sceneSource) {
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
}

void ExperimentPass::replaceTexture(const TextureAsset& before, const TextureAsset& after) {
    for (auto& use : uses_)
        if (use.texture == &before) {
            use.texture = &after;
            use.sampler = after.sampler->handle;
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
