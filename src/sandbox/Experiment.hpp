#pragma once
#include "rhi/GpuProfiler.hpp"
#include "rhi/NeuralReadback.hpp"
#include "rhi/RenderGraphExecutor.hpp"
#include "sandbox/ExperimentPass.hpp"
#include "sandbox/SceneGpu.hpp"
#include <memory>

namespace vsb {
class EnvironmentMaps;
class Experiment {
public:
    Experiment(const VulkanContext& gpu, const Manifest& manifest, VkExtent2D extent, CameraConfig config,
               TextureCache& cache, const Experiment* previous, bool forceAssets, SceneDocument* scene,
               ShaderCompiler& compiler, Telemetry* telemetry = nullptr, bool picking = false);

    void record(std::size_t slot, VkCommandBuffer commands, float delta, bool headless, bool advance = true);
    void saveModel(const std::filesystem::path& destination, unsigned dtype = 1) const;
    void preserve(const Experiment& previous);
    void prepareSprite(const VulkanContext& gpu, TextureCache& cache, const SceneDocument& document,
                       const Sprite2DComponent& sprite, bool force = false);
    const GpuImage& target(const std::string& name) const;
    const GpuImage& prepareSample(VkCommandBuffer commands, const std::string& name = "final");
    void retainSceneDepth();
    const GpuImage* prepareSceneDepth(VkCommandBuffer commands);
    void prepareReadback(VkCommandBuffer commands);
    bool needsFrame() const {
        if (environmentPending_ && !scene_->document().commands.previewing(PreviewSource::inspector) &&
            !scene_->document().commands.previewing(PreviewSource::gizmo))
            return true;
        return invalidated_ || view2D != recordedView_ || !rendered_ || explicitReset_ || camera.state() != recordedCamera_ || (scene_ && scene_->needsFrame());
    }
    void resetSimulation() {
        metrics.reset();
        simulationFrame_ = 0;
        time_ = 0.0f;
        explicitReset_ = true;
        ++resetRevision_;
    }
    std::uint64_t resetRevision() const { return resetRevision_; }

    std::uint64_t frame() const { return simulationFrame_; }
    const GpuResources& resources() const { return resources_; }
    const rg::Graph& graph() const { return graph_; }
    bool premultipliedOutput() const { return premultipliedOutput_; }
    bool hasPremultipliedOutput() const { return hasPremultipliedOutput_; }
    std::vector<std::vector<rg::Barrier>> referenceBarriers() const;

    SceneGpu* sceneGpu() { return scene_.get(); }
    DrawImage draw;
    std::string name;
    Camera camera;
    Camera2D view2D;
    void invalidate() { invalidated_ = true; }
    GpuProfiler profiler;
    bool neural() const { return bool(readback_); }
    std::optional<NeuralMetrics> metrics;
    void collectMetrics(std::size_t slot) {
        if (readback_) metrics = readback_->collect(slot);
    }

private:
    void refreshEnvironment();
    const VulkanContext& gpu_;
    TextureCache& cache_;
    std::shared_ptr<EnvironmentMaps> environment_;
    bool environmentPending_ = false;
    GpuResources resources_;
    bool neural3D_ = false;
    std::unique_ptr<NeuralReadback> readback_;
    rg::Graph graph_;
    rg::Planner planner_;
    std::string sceneDepth_;
    RenderGraphExecutor executor_;
    std::unique_ptr<SceneGpu> scene_;
    std::map<std::string, std::unique_ptr<GpuMesh>> meshes_;
    std::uint64_t simulationFrame_ = 0;
    std::uint64_t resetRevision_ = 0;
    float time_ = 0.0f;
    std::uint32_t recordedFrame_ = 0;
    float recordedTime_ = 0.0f;
    bool explicitReset_ = false;
    bool rendered_ = false;
    bool premultipliedOutput_ = false, hasPremultipliedOutput_ = false;
    CameraConfig recordedCamera_;
    Camera2D recordedView_;
    bool invalidated_ = false;
    DeletionQueue cleanup_;

public:
    std::vector<std::unique_ptr<ExperimentPass>> passes;
};
}
