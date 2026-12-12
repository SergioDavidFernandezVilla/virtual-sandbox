#pragma once
#include "core/GpuTimings.hpp"
#include "core/ParamValue.hpp"
#include "core/Report.hpp"
#include "scene/SceneOps.hpp"
#include <nlohmann/json_fwd.hpp>
#include <memory>
#include <array>
#include <map>
#include <optional>

namespace vsb {
struct LoadExperiment { std::string path; };
struct ReloadExperiment { bool reloadAssets = false; };
struct GetState {
    bool includeScene = false;
    bool revision = false;
    std::optional<std::string> since;
    std::vector<std::string> sections, passes, entities;
};
struct SetParams { std::string pass; std::map<std::string, ParamValue> values; };
struct SetCamera {
    std::optional<std::array<float, 3>> pos;
    std::optional<std::array<float, 3>> target;
    std::optional<float> fov;
    std::optional<std::string> mode;
};
struct StepAndCapture {
    std::uint32_t frames = 1;
    std::optional<std::string> out;
    bool resetSim = false;
};
struct GetNeuralMetrics {};
struct GetGpuTimings {};
struct GetRenderGraph {
    std::uint32_t offset = 0, limit = 8, barrierOffset = 0;
    bool verbose = false;
};
struct SweepStep { SetParams patch; std::uint32_t frames = 1; };
struct StartRenderJob { StepAndCapture capture; std::vector<SweepStep> sweep; };
struct GetJob { std::string id; };
struct CancelJob { std::string id; };
struct GetSessionMetrics {};
struct SessionContext { std::string session, model, task; };
struct RequestContext { std::uint64_t client = 0, request = 0; SessionContext model; };
struct SceneUndo {};
struct SceneRedo {};
struct SceneSave { std::optional<std::string> path; };
using SceneCommand = std::variant<BatchCommand, SceneUndo, SceneRedo, SceneSave>;

using ControlRequest = std::variant<LoadExperiment, ReloadExperiment, GetState, SetParams, SetCamera,
                                    StepAndCapture, GetNeuralMetrics, GetGpuTimings, SceneCommand, StartRenderJob, GetJob, CancelJob,
                                    GetSessionMetrics, SessionContext, GetRenderGraph>;

struct ControlError { std::string message; std::string code{}; std::string job{}; };
struct LoadResult {
    bool ok = false;
    std::string experiment;
    std::vector<std::string> passes;
    std::vector<ShaderError> errors;
    bool fallback = false;
    std::string subject{};
    std::optional<bool> cleanFrame{};
};
struct CameraState {
    std::string mode;
    std::array<float, 3> pos{};
    std::array<float, 3> target{};
    float fov = 0;
};
struct ParamState { std::string name; std::string type; ParamValue value; };
struct PassState { std::string name; std::vector<ParamState> params; };
struct TextureState {
    std::string name;
    std::array<std::uint32_t, 2> size{};
    std::string format;
    std::uint32_t mipmaps = 0;
};
struct BufferState {
    std::string name;
    std::uint32_t count = 0;
    std::uint32_t stride = 0;
    std::string source;
};
struct ProjectState { std::string name; std::string root; };
struct EntityState {
    SceneEntity entity;
    glm::vec3 worldPosition;
};
struct EcsState {
    std::string path;
    bool dirty = false;
    std::size_t undoDepth = 0, redoDepth = 0;
    std::vector<EntityState> entities;
};
struct SceneCommandResult {
    bool dirty;
    std::size_t undoDepth, redoDepth;
    std::vector<std::string> created;
};
struct SceneState {
    std::optional<EcsState> scene;
    std::optional<ProjectState> project;
    std::string experiment;
    std::array<std::uint32_t, 2> resolution{};
    std::uint64_t frame = 0;
    std::optional<CameraState> camera;
    std::vector<PassState> passes;
    std::vector<TextureState> textures;
    std::vector<BufferState> buffers;
    std::vector<ShaderError> errors;
    bool fallback = false;
    std::uint64_t generation = 0;
};
struct ParamsResult {
    std::vector<std::string> applied;
    std::map<std::string, std::string> invalid;
};
struct CaptureResult {
    std::uint64_t frame = 0;
    std::optional<std::string> out;
    GpuFrameTime gpuMs;
    std::vector<std::string> validationErrors;
    std::vector<ValidationDetail> validationDetails{};
    std::uint64_t validationCount = 0;
    std::string job{};
};
struct TimingResult {
    GpuTimingSnapshot gpu;
    std::vector<std::string> validationErrors;
    std::vector<ValidationDetail> validationDetails{};
    std::uint64_t validationCount = 0;
};

enum class JobState { queued, running, completed, cancelled, failed };
struct JobInfo {
    std::string id;
    JobState state = JobState::queued;
    std::uint32_t completed = 0, total = 0;
    std::optional<CaptureResult> result;
    std::string error;
};
struct JsonResult { std::shared_ptr<const nlohmann::json> value; };

using ControlReply = std::variant<ControlError, LoadResult, SceneState, ParamsResult, CameraState,
                                  CaptureResult, TimingResult, SceneCommandResult, JobInfo, JsonResult>;
}
