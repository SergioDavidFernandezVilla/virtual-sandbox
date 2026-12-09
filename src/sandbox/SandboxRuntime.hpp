#pragma once
#include "sandbox/Experiment.hpp"
#include "sandbox/FileWatcher.hpp"
#include <functional>

namespace vsb {
struct CliOptions;
VkExtent2D experimentExtent(const Manifest& manifest, const CliOptions& options);

class SandboxRuntime {
public:
    SandboxRuntime(const VulkanContext& gpu, const CliOptions& options, Report& report,
                   const Manifest* initial);
    bool load(const std::filesystem::path& path);
    bool reload(bool manual, bool forceAssets = false);
    bool active() const { return current_ != nullptr; }
    Experiment& experiment() { return *current_; }
    const std::filesystem::path& path() const { return manifestPath_; }
    bool resize(VkExtent2D extent);
    void unload();
    void beforeReplace(std::function<void()> callback) { beforeReplace_ = std::move(callback); }

private:
    const VulkanContext& gpu_;
    const CliOptions& options_;
    Report& report_;
    FileWatcher watcher_;
    TextureCache textures_;
    std::unique_ptr<Experiment> current_;
    std::optional<Manifest> activeManifest_;
    std::optional<VkExtent2D> viewportExtent_;
    std::function<void()> beforeReplace_;
    std::filesystem::path manifestPath_;
    std::vector<std::filesystem::path> activeShaders_;

    void activate(const Manifest& manifest, bool preserve, bool forceAssets = false);
    bool attempt(const std::filesystem::path& path, bool preserve, bool forceAssets = false);
    void watch(const Manifest& manifest, bool includeActive);
    void showError(ShaderError error);
};
}
