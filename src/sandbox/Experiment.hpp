#pragma once
#include "rhi/GpuProfiler.hpp"
#include "sandbox/ExperimentPass.hpp"
#include "sandbox/SceneGpu.hpp"
#include <memory>

namespace vsb {
class Experiment {
public:
    Experiment(const VulkanContext& gpu, const Manifest& manifest, VkExtent2D extent, CameraConfig config,
               TextureCache& cache, const Experiment* previous, bool forceAssets, SceneDocument* scene);

    void record(std::size_t slot, VkCommandBuffer commands, float delta, bool headless, bool advance = true);
    void preserve(const Experiment& previous);
    void prepareSample(VkCommandBuffer commands);
    void prepareReadback(VkCommandBuffer commands);
    bool needsFrame() const {
        return !rendered_ || explicitReset_ || camera.state() != recordedCamera_ || (scene_ && scene_->needsFrame());
    }
    void resetSimulation() { simulationFrame_ = 0; time_ = 0.0f; explicitReset_ = true; }

    std::uint64_t frame() const { return simulationFrame_; }
    const GpuResources& resources() const { return resources_; }

    SceneGpu* sceneGpu() { return scene_.get(); }
    DrawImage draw;
    std::string name;
    Camera camera;
    GpuProfiler profiler;

private:
    GpuResources resources_;
    std::unique_ptr<SceneGpu> scene_;
    std::map<std::string, std::unique_ptr<GpuMesh>> meshes_;
    std::uint64_t simulationFrame_ = 0;
    float time_ = 0.0f;
    std::uint32_t recordedFrame_ = 0;
    float recordedTime_ = 0.0f;
    bool explicitReset_ = false;
    bool rendered_ = false;
    CameraConfig recordedCamera_;
    DeletionQueue cleanup_;

public:
    std::vector<std::unique_ptr<ExperimentPass>> passes;
};
}
