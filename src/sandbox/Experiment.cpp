#include "sandbox/Experiment.hpp"
#include "core/Telemetry.hpp"
#include "sandbox/EnvironmentMaps.hpp"
#include <algorithm>
#include <cstring>

namespace vsb {
namespace {
PassShaders compile(ShaderCompiler& compiler, const PassSpec& pass) try {
    if (pass.render2D) {
        const auto path = shaderPathFromUtf8(VSB_RENDER_2D_SHADER_DIR);
        return {compiler.compile(path / "batch_2d.vert", ShaderStage::vertex),
                &compiler.compile(path / "batch_2d.frag", ShaderStage::fragment)};
    }
    if (!pass.graphics)
        return {compiler.compile(pass.shader)};
    const auto& vertex = compiler.compile(pass.graphics->vertex, ShaderStage::vertex);
    const auto& fragment = compiler.compile(pass.graphics->fragment, ShaderStage::fragment);
    if (pass.graphics->skyVertex.empty())
        return {vertex, &fragment};
    return {vertex, &fragment, &compiler.compile(pass.graphics->skyVertex, ShaderStage::vertex),
            &compiler.compile(pass.graphics->skyFragment, ShaderStage::fragment)};
} catch (ExperimentError& error) {
    error.detail.pass = pass.name;
    if (error.detail.code.empty()) error.detail.code = "shader_compile";
    throw;
}

std::vector<std::string> passNames(const Manifest& manifest, const SceneDocument* doc) {
    std::vector<std::string> names;
    for (const auto index : manifest.graph.order)
        names.push_back(manifest.passes[index].name);
    if (SceneGpu::hasSurfaces(doc)) {
        names.emplace_back("neural_shadow");
        names.emplace_back("neural_forward");
    }
    return names;
}
}

Experiment::Experiment(const VulkanContext& gpu, const Manifest& manifest, VkExtent2D extent, CameraConfig config,
    TextureCache& cache, const Experiment* previous, bool forceAssets, SceneDocument* scene, ShaderCompiler& compiler,
    Telemetry* telemetry, bool picking)
    : draw(gpu, extent), name(manifest.name), camera(config), profiler(gpu, passNames(manifest, scene)),
      gpu_(gpu), cache_(cache), resources_([&] {
          const TelemetrySpan load(telemetry, "resource_load", manifest.name);
          return GpuResources(gpu, manifest, draw, cache, previous ? &previous->resources_ : nullptr, forceAssets);
      }()), graph_(manifest.graph) {
    neural3D_ = manifest.neural3D;
    if (manifest.neuralSdf) readback_ = std::make_unique<NeuralReadback>(gpu);
    for (const auto index : graph_.order) {
        const auto& spec = manifest.passes[index];
        if (spec.render2D && spec.outputs.front() == "final")
            hasPremultipliedOutput_ = true;
    }
    if (previous) {
        for (const auto& [resource, buffer] : resources_.buffers) {
            const auto old = previous->resources_.buffers.find(resource);
            const auto state = previous->planner_.states.find({resource, 0});
            if (old != previous->resources_.buffers.end() && old->second.handle == buffer.handle &&
                state != previous->planner_.states.end())
                planner_.states.emplace(state->first, state->second);
        }
    }
    std::uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, families.data());
    const auto& family = families.at(gpu.queueFamily);
    if (!(family.queueFlags & VK_QUEUE_COMPUTE_BIT) && std::ranges::any_of(manifest.passes,
        [](const PassSpec& pass) { return !pass.graphics; }))
        throw std::runtime_error("The graphics queue does not support compute experiments");
    if (scene) {
        view2D = scene->camera2D;
        const TelemetrySpan load(telemetry, "resource_load", "scene_meshes");
        scene_ = std::make_unique<SceneGpu>(gpu, manifest, *scene, picking);
    }
    if (manifest.pbrEnvironment) {
        environment_ = cache.environment(gpu, compiler, EnvironmentMaps::key(*scene), forceAssets);
        for (std::size_t i = 0; i < environmentBindings.size(); ++i)
            resources_.textures.emplace(environmentBindings[i], environment_->maps[i]);
    }
    if (scene)
        for (const auto& id : scene->scene.orderedIds())
            if (const auto sprite = scene->scene.entity(id).sprite2D)
                prepareSprite(gpu, cache, *scene, *sprite, forceAssets);
    std::vector<ShaderLayout> layouts;
    std::map<VkDescriptorType, std::uint32_t> counts;
    for (const auto& spec : manifest.passes) {
        const auto shaders = compile(compiler, spec);
        if (spec.render2D) {
            layouts.emplace_back();
            continue;
        }
        auto reflected = reflectShader(shaders.first, spec);
        if (shaders.fragment)
            reflected = mergeLayouts(std::move(reflected), reflectShader(*shaders.fragment, spec), spec);
        if (shaders.skyVertex) {
            const auto skyVertex = reflectShader(*shaders.skyVertex, spec);
            const auto skyFragment = reflectShader(*shaders.skyFragment, spec);
            if (!skyVertex.vertexInputs.empty() || !skyVertex.resources.empty() || skyVertex.pushBytes ||
                skyVertex.cameraBinding || skyVertex.scenePbrBinding || skyVertex.sceneObjectsBinding ||
                skyVertex.sceneLightsBinding || skyVertex.paramBinding || skyFragment.pushBytes)
                throw ExperimentError({displayPath(spec.graphics->skyVertex), 0, "Unsupported skybox shader interface"});
            reflected = mergeLayouts(std::move(reflected), skyFragment, spec);
        }
        for (const auto& binding : reflected.resources)
            ++counts[binding.type];
        if (!scene_ && (reflected.sceneObjectsBinding || reflected.sceneLightsBinding || reflected.scenePbrBinding))
            throw ExperimentError({displayPath(manifest.path), spec.line, "Scene buffers require a scene"});
        if (reflected.sceneObjectsBinding)
            ++counts[VK_DESCRIPTOR_TYPE_STORAGE_BUFFER];
        if (reflected.scenePbrBinding)
            ++counts[VK_DESCRIPTOR_TYPE_STORAGE_BUFFER];
        if (reflected.sceneLightsBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        if (reflected.paramBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        if (reflected.cameraBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        layouts.push_back(std::move(reflected));

        if (spec.graphics && !spec.graphics->sceneSource && !meshes_.contains(spec.graphics->mesh)) {
            const TelemetrySpan load(telemetry, "resource_load", spec.graphics->mesh);
            const auto& path = manifest.meshes.at(spec.graphics->mesh);
            meshes_.emplace(spec.graphics->mesh, std::make_unique<GpuMesh>(gpu, loadMesh(path)));
        }
    }

    std::vector<VkDescriptorPoolSize> sizes;
    for (const auto& [type, count] : counts)
        sizes.push_back({type, count});
    VkDescriptorPoolCreateInfo poolInfo{};
    poolInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolInfo.maxSets = static_cast<std::uint32_t>(manifest.passes.size());
    poolInfo.poolSizeCount = static_cast<std::uint32_t>(sizes.size());
    poolInfo.pPoolSizes = sizes.data();
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VK_CHECK(vkCreateDescriptorPool(gpu.device, &poolInfo, nullptr, &pool));
    cleanup_.push([device = gpu.device, pool] { vkDestroyDescriptorPool(device, pool, nullptr); });
    for (std::size_t i = 0; i < manifest.passes.size(); ++i) {
        const auto& spec = manifest.passes[i];
        const auto* mesh = spec.graphics && !spec.render2D && !spec.graphics->sceneSource ?
            meshes_.at(spec.graphics->mesh).get() : nullptr;
        passes.push_back(std::make_unique<ExperimentPass>(gpu, pool, manifest, spec, compile(compiler, spec),
            std::move(layouts[i]), resources_, extent, mesh, scene_.get(), scene));
        if (auto* depth = passes.back()->depthImage()) {
            executor_.depth.emplace(depthResource(spec), depth);
            if (spec.graphics->sceneSource && !spec.outputs.empty() &&
                depth->extent.width == extent.width && depth->extent.height == extent.height)
                sceneDepth_ = depthResource(spec);
        }
        for (auto& use : graph_.passes[i].uses) {
            for (const auto& binding : passes.back()->bindings()) {
                if (binding.resource == use.resource && binding.alternate == use.alternate)
                    use.stages = binding.stages;
            }
        }
    }

}

void Experiment::refreshEnvironment() {
    auto& document = scene_->document();
    environmentPending_ = document.commands.previewing(PreviewSource::inspector) ||
                          document.commands.previewing(PreviewSource::gizmo);
    if (environmentPending_)
        return;
    // File versions are reloaded through SandboxRuntime so a failed asset reload keeps the active environment.
    if (environment_->source.hdr && !document.renderSettings.hdr.empty())
        return;
    auto source = EnvironmentMaps::key(document);
    if (source == environment_->source)
        return;
    ShaderCompiler compiler;
    auto updated = cache_.environment(gpu_, compiler, std::move(source));
    for (std::size_t i = 0; i < environmentBindings.size(); ++i) {
        auto& texture = resources_.textures.at(environmentBindings[i]);
        for (auto& pass : passes)
            pass->replaceTexture(*texture, *updated->maps[i]);
        texture = updated->maps[i];
    }
    environment_ = std::move(updated);
}

void Experiment::record(std::size_t slot, VkCommandBuffer commands, float delta, bool headless, bool advance) {
    const bool initialize = !rendered_ || explicitReset_;
    if (initialize) {
        resources_.reset(commands, explicitReset_, graph_, planner_, executor_);
        explicitReset_ = false;
    }
    if (scene_) {
        if (environment_ && (environmentPending_ || scene_->needsFrame()))
            refreshEnvironment();
        scene_->prepareFrame(camera.uniforms(float(draw.extent.width) / float(draw.extent.height)), slot);
    }
    if (scene_ && !scene_->surfaces.empty() && profiler.passCount() == graph_.order.size())
        profiler.addIntervals("neural_shadow", "neural_forward");
    profiler.begin(slot, commands);
    if (initialize || advance) {
        recordedFrame_ = static_cast<std::uint32_t>(simulationFrame_);
        recordedTime_ = headless ? static_cast<float>(simulationFrame_) * delta : time_;
    }
    bool replay = false;
    unsigned repeat = 1;
    if (neural3D_ && advance) {
        const auto& objective = *passes[graph_.order.front()];
        for (const auto& member : objective.layout.members)
            if (member.name == "steps_per_frame" && member.kind == ParamKind::unsignedInteger) {
                std::memcpy(&repeat, objective.paramData(member), sizeof(repeat));
                repeat = std::clamp(repeat, 1u, 8u);
            }
    }
    for (std::size_t position = 0; position < graph_.order.size();) {
        const auto current = position++;
        const auto i = graph_.order[current];
        const auto& pass = passes[i];
        // Initialize new resources once. Subsequent paused redraws read the existing simulation state.
        if (pass->training && !advance) continue;
        if (!initialize && (pass->once || (!neural() && !advance && pass->writesSimulationState())))
            continue;
        const bool labelPass = vkCmdBeginDebugUtilsLabelEXT && vkCmdEndDebugUtilsLabelEXT;
        if (labelPass) {
            VkDebugUtilsLabelEXT label{};
            label.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT;
            label.pLabelName = pass->name.c_str();
            vkCmdBeginDebugUtilsLabelEXT(commands, &label);
        }
        profiler.beginPass(slot, commands, current);
        const auto& uses = graph_.passes[i].uses;
        executor_.apply(commands, planner_.before(graph_, uses), resources_);
        if (profiler.passCount() == graph_.order.size()+2 && pass->layout.materialBindings) {
            pass->surfaceTiming = [&](bool begin) {
                profiler.endPass(slot, commands);
                const size_t neural = graph_.order.size() + (pass->shadowOnly() ? 0u : 1u);
                profiler.beginPass(slot, commands, begin ? neural : current);
            };
        }
        pass->record(commands, camera, view2D, recordedTime_, advance ? delta : 0.0f, recordedFrame_, replay);
        pass->surfaceTiming = {};
        for (const auto& use : uses)
            if (use.resource == "final" && (use.use == rg::Use::color_write || use.use == rg::Use::storage_write))
                premultipliedOutput_ = graph_.passes[i].type == "render_2d";
        planner_.finish(uses);
        for (const auto& use : uses)
            if (use.alternate)
                resources_.images.at(use.resource).current = planner_.current.at(use.resource);
        profiler.endPass(slot, commands);
        if (labelPass)
            vkCmdEndDebugUtilsLabelEXT(commands);
        // Replay the validated objective..advance block with the same barrier planner.
        if (neural3D_ && position == 6) {
            replay = --repeat != 0;
            if (replay) position = 0;
        }
    }
    if (readback_) {
        const rg::UseOf use{"summary", rg::Use::transfer_src, rg::copy};
        executor_.apply(commands, planner_.before(graph_, {&use, 1}), resources_);
        readback_->copy(commands, slot, resources_.buffers.at("summary").handle);
    }
    invalidated_ = false;
    recordedView_ = view2D;
    rendered_ = true;
    recordedCamera_ = camera.state();
    if (advance) {
        ++simulationFrame_;
        time_ += delta;
    }
}

const GpuImage& Experiment::target(const std::string& targetId) const {
    if (const auto it = executor_.depth.find(targetId); it != executor_.depth.end())
        return *it->second;
    const auto& resource = resources_.images.at(targetId);
    return resource.images.at(resource.current);
}

const GpuImage& Experiment::prepareSample(VkCommandBuffer commands, const std::string& targetId) {
    const auto& image = target(targetId);
    if (targetId != "final" && (!image.inspectable || image.layout == VK_IMAGE_LAYOUT_UNDEFINED))
        return prepareSample(commands);
    const rg::UseOf use{targetId, rg::Use::sampled_read, rg::fragment};
    executor_.apply(commands, planner_.before(graph_, {&use, 1}), resources_);
    return image;
}

void Experiment::retainSceneDepth() {
    if (!sceneDepth_.empty())
        executor_.depth.at(sceneDepth_)->preserveDepth = true;
}

const GpuImage* Experiment::prepareSceneDepth(VkCommandBuffer commands) {
    if (sceneDepth_.empty() || target(sceneDepth_).layout == VK_IMAGE_LAYOUT_UNDEFINED)
        return nullptr;
    const rg::UseOf use{sceneDepth_, rg::Use::depth_load};
    executor_.apply(commands, planner_.before(graph_, {&use, 1}), resources_);
    return &target(sceneDepth_);
}

void Experiment::prepareReadback(VkCommandBuffer commands) {
    const rg::UseOf use{"final", rg::Use::transfer_src};
    executor_.apply(commands, planner_.before(graph_, {&use, 1}), resources_);
}

std::vector<std::vector<rg::Barrier>> Experiment::referenceBarriers() const {
    rg::Planner snapshot;
    std::vector<std::vector<rg::Barrier>> result;
    result.push_back(snapshot.before(graph_, resources_.initialUses(true)));
    for (const auto i : graph_.order) {
        const auto& uses = graph_.passes[i].uses;
        result.push_back(snapshot.before(graph_, uses));
        snapshot.finish(uses);
    }
    if (neural()) {
        const rg::UseOf use{"summary", rg::Use::transfer_src, rg::copy};
        result.push_back(snapshot.before(graph_, {&use, 1}));
    }
    return result;
}

void Experiment::preserve(const Experiment& previous) {
    for (const auto& pass : passes) {
        const auto old = std::ranges::find_if(previous.passes, [&](const auto& item) { return item->name == pass->name; });
        if (old != previous.passes.end())
            pass->preserve(**old);
    }
}
}
