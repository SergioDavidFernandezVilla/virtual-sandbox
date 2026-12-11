#pragma once
#include "control/ControlTypes.hpp"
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
                  const EditorApp* interactiveEditor)
        : gpu_(gpu), runtime_(runtime), renderer_(renderer), report_(report), control_(control), project_(project),
          interactiveEditor_(interactiveEditor) {}
    void process(ControlCommand& command);

private:
    ControlReply perform(const LoadExperiment& request);
    ControlReply perform(const ReloadExperiment& request);
    ControlReply perform(const GetState& request);
    ControlReply perform(const SceneCommand& request);
    ControlReply perform(const SetParams& request);
    ControlReply perform(const SetCamera& request);
    ControlReply perform(const StepAndCapture& request);
    ControlReply perform(const GetGpuTimings& request);
    LoadResult loadResult(bool success) const;

    const VulkanContext& gpu_;
    SandboxRuntime& runtime_;
    FrameRenderer& renderer_;
    Report& report_;
    const ControlQueue* control_;
    const std::optional<Project>& project_;
    const EditorApp* interactiveEditor_;
};
}
