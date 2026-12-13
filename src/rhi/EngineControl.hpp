#pragma once
#include "control/ControlTypes.hpp"
#include "control/RenderJobs.hpp"
#include "core/Camera.hpp"
#include "scene/Components.hpp"
#include "editor/ProjectManager.hpp"

namespace vsb {
class FrameRenderer;
class EditorApp;
class SandboxRuntime;
class ControlQueue;
struct VulkanContext;
struct ControlCommand;

class EngineControl {
public:
    EngineControl(const VulkanContext& gpu, SandboxRuntime& runtime, FrameRenderer& renderer,
                  Report& report, const ControlQueue* control, const std::optional<Project>& project,
                  const EditorApp* interactiveEditor, bool protectUnsaved = false);
    void process(ControlCommand& command);
    bool hasJobs() const { return jobs_.pending(); }
    std::optional<JobInfo> currentJob() {
        auto* work = jobs_.front();
        return work && !work->legacy ? std::optional(work->info) : std::nullopt;
    }
    void cancelJob(std::string id) { perform(CancelJob{std::move(id)}); }
    bool tickJob();
    void stopJobs() { jobs_.stop(); }
    void previewFrame(std::uint64_t validationBefore);

private:
    ControlReply perform(const LoadExperiment& request);
    ControlReply perform(const ReloadExperiment& request);
    ControlReply perform(const GetState& request);
    ControlReply perform(const SceneCommand& request);
    ControlReply perform(const SetParams& request);
    ControlReply perform(const SetCamera& request);
    ControlReply perform(const GetNeuralMetrics& request);
    ControlReply perform(const GetGpuTimings& request);
    ControlReply perform(const GetRenderGraph& request);
    ControlReply perform(const GetJob& request);
    ControlReply perform(const CancelJob& request);
    ControlReply perform(const GetSessionMetrics& request);
    ControlReply perform(const SessionContext& request);
    ControlReply enqueue(StartRenderJob request, RequestContext context,
                         std::optional<std::promise<ControlReply>>* legacy = nullptr);
    std::optional<CaptureResult> renderJob(const RenderJobs::Work& work);
    void finishedJob(const RenderJobs::Work& work);
    void observe(const ControlCommand& command, const ControlReply& reply);
    LoadResult loadResult(bool success) const;

    const VulkanContext& gpu_;
    SandboxRuntime& runtime_;
    FrameRenderer& renderer_;
    Report& report_;
    const ControlQueue* control_;
    const std::optional<Project>& project_;
    const EditorApp* interactiveEditor_;
    bool protectUnsaved_;
    struct Boundary {
        CameraConfig camera;
        Camera2D camera2D;
        std::vector<ParamValue> params;
        std::uint64_t frame, reset;
        std::size_t scene;
        bool operator==(const Boundary&) const = default;
    };
    Boundary boundary();
    std::optional<Boundary> previous_;
    std::string previousJob_;
    std::vector<double> jobHostMs_, jobGpuMs_;
    std::optional<std::pair<RequestContext, std::string>> preview_;
    RenderJobs jobs_;
};
}
