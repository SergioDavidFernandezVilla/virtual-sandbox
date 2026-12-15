#include "sandbox/SandboxRuntime.hpp"
#include "core/CliOptions.hpp"
#include "core/Telemetry.hpp"
#include <algorithm>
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
        if (pass.render2D)
            continue; // The compiler adds the built-in shaders to its dependency index.
        if (pass.graphics) {
            paths.push_back(pass.graphics->vertex);
            paths.push_back(pass.graphics->fragment);
            if (!pass.graphics->skyVertex.empty()) {
                paths.push_back(pass.graphics->skyVertex);
                paths.push_back(pass.graphics->skyFragment);
            }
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
        ShaderCompiler compiler(nullptr, {}, report_.telemetry);
        activate(*initial, scene_.get(), false, false, compiler);
        if (!options.headless && options.hotReload)
            watch(*initial, true);
    } catch (const ExperimentError& error) {
        report_.shaderErrors.push_back(error.detail);
        throw;
    } catch (const std::exception& error) {
        report_.shaderErrors.push_back({displayPath(initial->path), 0, error.what()});
        throw;
    }
}

void SandboxRuntime::activate(const Manifest& manifest, SceneDocument* scene, bool preserve, bool forceAssets,
                              ShaderCompiler& compiler) {
    auto config = manifest.camera;
    if (options_.camera) {
        const auto& value = *options_.camera;
        config.position = {value[0], value[1], value[2]};
        config.target = {value[3], value[4], value[5]};
    }
    const TelemetrySpan build(report_.telemetry, "candidate_build", manifest.name);
    auto next = std::make_unique<Experiment>(gpu_, manifest,
        viewportExtent_.value_or(experimentExtent(manifest, options_)), config,
        textures_, preserve ? current_.get() : nullptr, forceAssets, scene, compiler, report_.telemetry,
        !options_.headless);
    std::vector<PassTiming> timings;
    std::vector<std::filesystem::path> shaders;
    for (const auto index : manifest.graph.order)
        timings.push_back({manifest.passes[index].name});
    if (SceneGpu::hasSurfaces(scene)) {
        timings.push_back({"neural_shadow"});
        timings.push_back({"neural_forward"});
    }
    appendFiles(shaders, manifest);
    if (scene && !scene->renderSettings.hdr.empty())
        shaders.push_back(scene->source.parent_path() / shaderPathFromUtf8(scene->renderSettings.hdr));
    if (scene)
        for (const auto& id : scene->scene.orderedIds()) {
            const auto entity = scene->scene.entity(id);
            if (entity.neural) shaders.push_back(scene->source.parent_path() / shaderPathFromUtf8(entity.neural->model));
            if (entity.mesh)
                shaders.push_back(next->sceneGpu()->meshPath(entity.mesh->mesh));
            if (entity.sprite2D && !entity.sprite2D->textureFile.empty())
                shaders.push_back(scene->source.parent_path() / shaderPathFromUtf8(entity.sprite2D->textureFile));
        }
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
    ++generation_;
    compiled_ = compiler.takeCompiled();
    if (scene)
        scene->commands.validateSprite([this](const auto& sprite) {
            current_->prepareSprite(gpu_, textures_, *scene_, sprite);
        });
    if (scene) {
        scene->commands.validateMesh([this](const std::string& name) { current_->sceneGpu()->prepareMesh(name); });
        scene->commands.validateNeural([this](const std::string& name) { current_->sceneGpu()->prepareNeural(name); });
    }
}

void SandboxRuntime::watch(const Manifest& manifest, bool includeActive) {
    std::vector<std::filesystem::path> paths{manifest.path};
    if (scene_)
        paths.push_back(scene_->path);
    if (includeActive)
        paths.insert(paths.end(), activeShaders_.begin(), activeShaders_.end());
    for (const auto& [dependency, shaders] : compiled_.dependents)
        paths.push_back(dependency);
    paths.insert(paths.end(), failedDependencies_.begin(), failedDependencies_.end());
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
    ShaderCompiler compiler(background && current_ ? &compiled_ : nullptr, pendingChanges_, report_.telemetry);
    std::optional<Manifest> candidate;
    try {
        std::unique_ptr<SceneDocument> next;
        auto* retained = preserve ? scene_.get() : nullptr;
        if (retained && activeManifest_ && (activeManifest_->pbrEnvironment || std::ranges::any_of(activeManifest_->passes, &PassSpec::render2D)) &&
            !retained->commands.dirty_since_save() && !retained->commands.previewing(PreviewSource::inspector) &&
            !retained->commands.previewing(PreviewSource::gizmo) &&
            (!background || pendingChanges_.contains(shaderDependencyPath(retained->path))))
            retained = nullptr;
        {
            const TelemetrySpan load(report_.telemetry, "scene_load");
            candidate = retained ?
                readManifest(retained->pipeline.empty() ? retained->source : retained->pipeline, retained) :
                readSandboxManifest(path, next);
        }
        const auto& manifest = *candidate;
        if (watchFiles && (preserve || !current_))
            watch(manifest, true);
        activate(manifest, retained ? retained : next.get(), preserve, forceAssets, compiler);
        if (!retained)
            scene_ = std::move(next);
        pendingChanges_.clear();
        failedDependencies_.clear();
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
    if (watchFiles && candidate && (preserve || !current_)) {
        const auto& discovered = compiler.discoveredPaths();
        failedDependencies_.insert(discovered.begin(), discovered.end());
        watch(*candidate, true);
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
        const auto view = current_->view2D;
        const auto manifest = *activeManifest_;
        const auto errors = report_.shaderErrors;
        viewportExtent_ = extent;
        ShaderCompiler compiler(&compiled_, {}, report_.telemetry);
        activate(manifest, scene_.get(), true, false, compiler);
        current_->camera.update(camera);
        current_->view2D = view;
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
    ++generation_;
    scene_.reset();
    activeManifest_.reset();
    viewportExtent_.reset();
    manifestPath_.clear();
    activeShaders_.clear();
    compiled_ = {};
    pendingChanges_.clear();
    failedDependencies_.clear();
    issue_.reset();
    watcher_.watch({});
    report_.experiment.clear();
    report_.passes.clear();
    report_.shaderErrors.clear();
    report_.width = options_.width;
    report_.height = options_.height;
}

bool SandboxRuntime::reload(bool manual, bool forceAssets) {
    if (playback_.active())
        return false;
    if (manifestPath_.empty()) {
        if (manual) {
            showError({"", 0, "No experiment to reload"});
            issue_ = RuntimeIssue{{}, true, report_.shaderErrors.front()};
        }
        return false;
    }
    if (!manual) {
        if (options_.headless || !options_.hotReload)
            return false;
        const auto changes = watcher_.changed();
        if (changes.empty())
            return false;
        pendingChanges_.insert(changes.begin(), changes.end());
    }
    return attempt(scene_ ? scene_->path : manifestPath_, true, forceAssets, !manual);
}
}
