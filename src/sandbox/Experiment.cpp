#include "sandbox/Experiment.hpp"
#include <algorithm>

namespace vsb {
namespace {
PassShaders compile(ShaderCompiler& compiler, const PassSpec& pass) {
    if (!pass.graphics)
        return {compiler.compile(pass.shader)};
    return {compiler.compile(pass.graphics->vertex, ShaderStage::vertex),
            &compiler.compile(pass.graphics->fragment, ShaderStage::fragment)};
}

std::vector<std::string> passNames(const Manifest& manifest) {
    std::vector<std::string> names;
    for (const auto& pass : manifest.passes)
        names.push_back(pass.name);
    return names;
}
}

Experiment::Experiment(const VulkanContext& gpu, const Manifest& manifest, VkExtent2D extent, CameraConfig config,
    TextureCache& cache, const Experiment* previous, bool forceAssets, SceneDocument* scene)
    : draw(gpu, extent), name(manifest.name), camera(config), profiler(gpu, passNames(manifest)),
      resources_(gpu, manifest, draw, cache, previous ? &previous->resources_ : nullptr, forceAssets) {
    std::uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, families.data());
    const auto& family = families.at(gpu.queueFamily);
    if (!(family.queueFlags & VK_QUEUE_COMPUTE_BIT) && std::ranges::any_of(manifest.passes,
        [](const PassSpec& pass) { return !pass.graphics; }))
        throw std::runtime_error("The graphics queue does not support compute experiments");
    if (scene)
        scene_ = std::make_unique<SceneGpu>(gpu, manifest, *scene);
    ShaderCompiler compiler;
    std::vector<ShaderLayout> layouts;
    std::map<VkDescriptorType, std::uint32_t> counts;
    for (const auto& spec : manifest.passes) {
        const auto shaders = compile(compiler, spec);
        auto reflected = reflectShader(shaders.first, spec);
        if (shaders.fragment)
            reflected = mergeLayouts(std::move(reflected), reflectShader(*shaders.fragment, spec), spec);
        for (const auto& binding : reflected.resources)
            ++counts[binding.type];
        if (!scene_ && (reflected.sceneObjectsBinding || reflected.sceneLightsBinding))
            throw ExperimentError({displayPath(manifest.path), spec.line, "SceneObjects and SceneLights require a scene"});
        if (reflected.sceneObjectsBinding)
            ++counts[VK_DESCRIPTOR_TYPE_STORAGE_BUFFER];
        if (reflected.sceneLightsBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        if (reflected.paramBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        if (reflected.cameraBinding)
            ++counts[VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER];
        layouts.push_back(std::move(reflected));

        if (spec.graphics && !spec.graphics->sceneSource && !meshes_.contains(spec.graphics->mesh)) {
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
        const auto* mesh = spec.graphics && !spec.graphics->sceneSource ? meshes_.at(spec.graphics->mesh).get() : nullptr;
        passes.push_back(std::make_unique<ExperimentPass>(gpu, pool, manifest, spec, compile(compiler, spec),
                                                         std::move(layouts[i]), resources_, extent, mesh, scene_.get()));
    }

}

void Experiment::record(std::size_t slot, VkCommandBuffer commands, float delta, bool headless, bool advance) {
    const bool initialize = !rendered_ || explicitReset_;
    if (initialize) {
        resources_.reset(commands, explicitReset_);
        explicitReset_ = false;
    }
    if (scene_)
        scene_->prepareFrame();
    profiler.begin(slot, commands);
    if (initialize || advance) {
        recordedFrame_ = static_cast<std::uint32_t>(simulationFrame_);
        recordedTime_ = headless ? static_cast<float>(simulationFrame_) * delta : time_;
    }
    for (std::size_t i = 0; i < passes.size(); ++i) {
        const auto& pass = passes[i];
        // Initialize new resources once. Subsequent paused redraws read the existing simulation state.
        if (!initialize && (pass->once || (!advance && pass->writesSimulationState())))
            continue;
        profiler.beginPass(slot, commands, i);
        pass->record(commands, camera, recordedTime_, advance ? delta : 0.0f, recordedFrame_);
        profiler.endPass(slot, commands);
    }
    rendered_ = true;
    recordedCamera_ = camera.state();
    if (advance) {
        ++simulationFrame_;
        time_ += delta;
    }
}

void Experiment::prepareSample(VkCommandBuffer commands) {
    auto& image = resources_.finalImage();
    if (image.layout != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
        imageBarrier(commands, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            {VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT});
}

void Experiment::prepareReadback(VkCommandBuffer commands) {
    auto& image = resources_.finalImage();
    if (image.layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
        imageBarrier(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            {VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT});
}

void Experiment::preserve(const Experiment& previous) {
    for (const auto& pass : passes) {
        const auto old = std::ranges::find_if(previous.passes, [&](const auto& item) { return item->name == pass->name; });
        if (old != previous.passes.end())
            pass->preserve(**old);
    }
}
}
