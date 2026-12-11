#include "sandbox/SandboxRuntime.hpp"
#include "core/CliOptions.hpp"
#include <iostream>

namespace vsb {
namespace {
void appendFiles(std::vector<std::filesystem::path>& paths, const Manifest& manifest) {
    for (const auto& [name, spec] : manifest.textures)
        paths.push_back(spec.path);
    for (const auto& [name, spec] : manifest.buffers) {
        if (!spec.initFile.empty())
            paths.push_back(spec.initFile);
    }
    for (const auto& pass : manifest.passes) {
        if (pass.graphics) {
            paths.push_back(pass.graphics->vertex);
            paths.push_back(pass.graphics->fragment);
            if (!pass.graphics->sceneSource)
                paths.push_back(manifest.meshes.at(pass.graphics->mesh));
        } else {
            paths.push_back(pass.shader);
        }
    }
}
}
Manifest readSandboxManifest(const std::filesystem::path& path, std::unique_ptr<SceneDocument>& scene) {
    if (!isScenePath(path))
        return readManifest(path);
    try {
        scene = load_scene(path);
    } catch (const SceneFileError& error) {
        throw ExperimentError({displayPath(path), error.line, error.what()});
    }
    return readManifest(scene->pipeline.empty() ? path : scene->pipeline, scene.get());
}

VkExtent2D experimentExtent(const Manifest& manifest, const CliOptions& options) {
    return {options.widthSpecified ? options.width : manifest.resolution[0],
            options.heightSpecified ? options.height : manifest.resolution[1]};
}

SandboxRuntime::SandboxRuntime(const VulkanContext& gpu, const CliOptions& options, Report& report,
                               const Manifest* initial, std::unique_ptr<SceneDocument> scene)
    : gpu_(gpu), options_(options), report_(report), scene_(std::move(scene)) {
    if (!initial)
        return;
    if (!options.headless && options.hotReload)
        watch(*initial, false);
    try {
        activate(*initial, scene_.get(), false);
    } catch (const ExperimentError& error) {
        report_.shaderErrors.push_back(error.detail);
        throw;
    } catch (const std::exception& error) {
        report_.shaderErrors.push_back({displayPath(initial->path), 0, error.what()});
        throw;
    }
}

void SandboxRuntime::activate(const Manifest& manifest, SceneDocument* scene, bool preserve, bool forceAssets) {
    auto config = manifest.camera;
    if (options_.camera) {
        const auto& value = *options_.camera;
        config.position = {value[0], value[1], value[2]};
        config.target = {value[3], value[4], value[5]};
    }
    auto next = std::make_unique<Experiment>(gpu_, manifest,
        viewportExtent_.value_or(experimentExtent(manifest, options_)), config,
        textures_, preserve ? current_.get() : nullptr, forceAssets, scene);
    std::vector<PassTiming> timings;
    std::vector<std::filesystem::path> shaders;
    for (const auto& pass : manifest.passes) {
        timings.push_back({pass.name});
    }
    appendFiles(shaders, manifest);
    if (scene)
        for (const auto& id : scene->scene.orderedIds())
            if (const auto mesh = scene->scene.entity(id).mesh)
                shaders.push_back(next->sceneGpu()->meshPath(mesh->mesh));
    if (current_) {
        VK_CHECK(vkDeviceWaitIdle(gpu_.device));
        if (preserve)
            next->preserve(*current_);
        if (beforeReplace_)
            beforeReplace_();
    }

    report_.experiment = manifest.name;
    report_.width = next->draw.extent.width;
    report_.height = next->draw.extent.height;
    report_.passes = std::move(timings);
    report_.shaderErrors.clear();
    report_.output.clear();
    report_.declarative = true;
    manifestPath_ = manifest.path;
    activeShaders_ = std::move(shaders);
    activeManifest_ = manifest;
    current_ = std::move(next);
    if (scene)
        scene->commands.validateMesh([this](const std::string& name) { current_->sceneGpu()->prepareMesh(name); });
}

void SandboxRuntime::watch(const Manifest& manifest, bool includeActive) {
    std::vector<std::filesystem::path> paths{manifest.path};
    if (includeActive)
        paths.insert(paths.end(), activeShaders_.begin(), activeShaders_.end());
    appendFiles(paths, manifest);
    watcher_.watch(paths);
}

void SandboxRuntime::showError(ShaderError error) {
    if (!options_.quiet)
        std::cerr << error.file << ':' << error.line << ": " << error.message << '\n';
    report_.logs.push(LogLevel::error, error.file + ':' + std::to_string(error.line) + " " + error.message);
    report_.shaderErrors.assign(1, std::move(error));
}

bool SandboxRuntime::attempt(std::filesystem::path path, bool preserve, bool forceAssets, bool background) {
    const bool watchFiles = !options_.headless && options_.hotReload;
    const bool keepLoadIssue = background && issue_ && !issue_->reload && issue_->path != path;
    report_.declarative = true;
    try {
        std::unique_ptr<SceneDocument> next;
        auto* retained = preserve ? scene_.get() : nullptr;
        const auto manifest = retained ?
            readManifest(retained->pipeline.empty() ? retained->source : retained->pipeline, retained) :
            readSandboxManifest(path, next);
        if (watchFiles && (preserve || !current_))
            watch(manifest, true);
        activate(manifest, retained ? retained : next.get(), preserve, forceAssets);
        if (!retained)
            scene_ = std::move(next);
        if (watchFiles)
            watch(manifest, true);
        if (!keepLoadIssue)
            issue_.reset();
        report_.logs.push(LogLevel::info, std::string(preserve ? "Reloaded " : "Loaded ") + manifest.name);
        return true;
    } catch (const ExperimentError& error) {
        showError(error.detail);
    } catch (const std::exception& error) {
        showError({displayPath(path), 0, error.what()});
    }
    if (!keepLoadIssue)
        issue_ = RuntimeIssue{std::move(path), preserve, report_.shaderErrors.front()};
    return false;
}

bool SandboxRuntime::load(const std::filesystem::path& path) {
    if (!current_) {
        manifestPath_ = path;
        if (!options_.headless && options_.hotReload)
            watcher_.watch({path});
    }
    return attempt(path, false);
}

void SandboxRuntime::suspendFailedLoadWatch() {
    if (!current_)
        watcher_.watch({});
}

bool SandboxRuntime::resize(VkExtent2D extent) {
    if (!current_ || !activeManifest_)
        return false;
    if (extent.width == current_->draw.extent.width && extent.height == current_->draw.extent.height) {
        viewportExtent_ = extent;
        return true;
    }
    try {
        const auto camera = current_->camera.state();
        const auto manifest = *activeManifest_;
        const auto errors = report_.shaderErrors;
        viewportExtent_ = extent;
        activate(manifest, scene_.get(), true);
        current_->camera.update(camera);
        report_.shaderErrors = errors;
        return true;
    } catch (const std::exception& error) {
        viewportExtent_ = current_->draw.extent;
        report_.logs.push(LogLevel::error, std::string("Resize viewport: ") + error.what());
        return false;
    }
}

void SandboxRuntime::unload() {
    if (current_) {
        VK_CHECK(vkDeviceWaitIdle(gpu_.device));
        if (beforeReplace_)
            beforeReplace_();
    }
    current_.reset();
    scene_.reset();
    activeManifest_.reset();
    viewportExtent_.reset();
    manifestPath_.clear();
    activeShaders_.clear();
    issue_.reset();
    watcher_.watch({});
    report_.experiment.clear();
    report_.passes.clear();
    report_.shaderErrors.clear();
    report_.width = options_.width;
    report_.height = options_.height;
}

bool SandboxRuntime::reload(bool manual, bool forceAssets) {
    if (manifestPath_.empty()) {
        if (manual) {
            showError({"", 0, "No experiment to reload"});
            issue_ = RuntimeIssue{{}, true, report_.shaderErrors.front()};
        }
        return false;
    }
    if (!manual && (options_.headless || !options_.hotReload || !watcher_.changed()))
        return false;
    return attempt(scene_ ? scene_->path : manifestPath_, true, forceAssets, !manual);
}
}
