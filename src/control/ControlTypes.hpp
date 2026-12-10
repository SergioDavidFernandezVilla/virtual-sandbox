#pragma once
#include "core/GpuTimings.hpp"
#include "core/ParamValue.hpp"
#include "core/Report.hpp"
#include "scene/SceneOps.hpp"
#include <array>
#include <map>
#include <optional>

namespace vsb {
struct LoadExperiment { std::string path; };
struct ReloadExperiment { bool reloadAssets = false; };
struct GetState { bool includeScene = false; };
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
struct GetGpuTimings {};
struct SceneUndo {};
struct SceneRedo {};
struct SceneSave { std::optional<std::string> path; };
using SceneCommand = std::variant<BatchCommand, SceneUndo, SceneRedo, SceneSave>;

using ControlRequest = std::variant<LoadExperiment, ReloadExperiment, GetState, SetParams, SetCamera,
                                    StepAndCapture, GetGpuTimings, SceneCommand>;

struct ControlError { std::string message; };
struct LoadResult {
    bool ok = false;
    std::string experiment;
    std::vector<std::string> passes;
    std::vector<ShaderError> errors;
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
};
struct TimingResult {
    GpuTimingSnapshot gpu;
    std::vector<std::string> validationErrors;
};

using ControlReply = std::variant<ControlError, LoadResult, SceneState, ParamsResult, CameraState,
                                  CaptureResult, TimingResult, SceneCommandResult>;
}
