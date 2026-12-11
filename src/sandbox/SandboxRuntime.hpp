#pragma once
#include "sandbox/Experiment.hpp"
#include "sandbox/FileWatcher.hpp"
#include <functional>

namespace vsb {
struct CliOptions;
Manifest readSandboxManifest(const std::filesystem::path& path, std::unique_ptr<SceneDocument>& scene);
VkExtent2D experimentExtent(const Manifest& manifest, const CliOptions& options);

struct RuntimeIssue {
    std::filesystem::path path;
    bool reload;
    ShaderError diagnostic;
};

class SandboxRuntime {
public:
    SandboxRuntime(const VulkanContext& gpu, const CliOptions& options, Report& report,
                   const Manifest* initial, std::unique_ptr<SceneDocument> scene = {});
    bool load(const std::filesystem::path& path);
    bool reload(bool manual, bool forceAssets = false);
    bool active() const { return current_ != nullptr; }
    Experiment& experiment() { return *current_; }
    const std::filesystem::path& path() const { return scene_ ? scene_->path : manifestPath_; }
    SceneDocument* scene() { return scene_.get(); }
    bool resize(VkExtent2D extent);
    const std::optional<RuntimeIssue>& issue() const { return issue_; }
    void suspendFailedLoadWatch();
    void unload();
    void beforeReplace(std::function<void()> callback) { beforeReplace_ = std::move(callback); }

private:
    const VulkanContext& gpu_;
    const CliOptions& options_;
    Report& report_;
    FileWatcher watcher_;
    TextureCache textures_;
    std::unique_ptr<SceneDocument> scene_;
    std::unique_ptr<Experiment> current_;
    std::optional<Manifest> activeManifest_;
    std::optional<VkExtent2D> viewportExtent_;
    std::function<void()> beforeReplace_;
    std::filesystem::path manifestPath_;
    std::optional<RuntimeIssue> issue_;
    std::vector<std::filesystem::path> activeShaders_;

    void activate(const Manifest& manifest, SceneDocument* scene, bool preserve, bool forceAssets = false);
    bool attempt(std::filesystem::path path, bool preserve, bool forceAssets = false, bool background = false);
    void watch(const Manifest& manifest, bool includeActive);
    void showError(ShaderError error);
};
}
