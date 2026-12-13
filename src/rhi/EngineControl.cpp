#include "rhi/EngineControl.hpp"
#include "control/ControlQueue.hpp"
#include "core/PathText.hpp"
#include "editor/EditorApp.hpp"
#include "rhi/FrameRenderer.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include "core/Telemetry.hpp"
#include <algorithm>

namespace vsb {
namespace {
constexpr float stepDelta = 1.0f / 60.0f;

CameraState cameraState(const Camera& camera) {
    const auto& state = camera.state();
    return {state.mode == CameraMode::orbit ? "orbit" : "free",
            {state.position.x, state.position.y, state.position.z},
            {state.target.x, state.target.y, state.target.z}, state.fovDegrees};
}

const char* paramType(ParamKind kind) {
    switch (kind) {
    case ParamKind::floating: return "float";
    case ParamKind::integer: return "int";
    case ParamKind::unsignedInteger: return "uint";
    case ParamKind::boolean: return "bool";
    case ParamKind::vec2: return "vec2";
    case ParamKind::vec3: return "vec3";
    case ParamKind::vec4: return "vec4";
    }
    return "";
}

glm::vec3 position(const std::array<float, 3>& value) {
    return {value[0], value[1], value[2]};
}
}

EngineControl::EngineControl(const VulkanContext& gpu, SandboxRuntime& runtime, FrameRenderer& renderer,
    Report& report, const ControlQueue* control, const std::optional<Project>& project, const EditorApp* interactiveEditor,
    bool protectUnsaved)
    : gpu_(gpu), runtime_(runtime), renderer_(renderer), report_(report), control_(control), project_(project),
      interactiveEditor_(interactiveEditor), protectUnsaved_(interactiveEditor || protectUnsaved),
      jobs_([this](const auto& work) { finishedJob(work); }) {}

void EngineControl::process(ControlCommand& command) {
    const TelemetryRequest telemetryContext(command.context);
    if (runtime_.playback().active() && std::visit([](const auto& request) {
        using T = std::decay_t<decltype(request)>;
        return std::is_same_v<T, LoadExperiment> || std::is_same_v<T, ReloadExperiment> ||
            std::is_same_v<T, SetParams> || std::is_same_v<T, SetCamera> || std::is_same_v<T, SceneCommand> ||
            std::is_same_v<T, StartRenderJob> || std::is_same_v<T, StepAndCapture>;
    }, command.request)) {
        command.response.set_value(ControlError{"Stop editor Play before modifying the experiment", "play_active"});
        return;
    }
    if (const auto* legacy = std::get_if<StepAndCapture>(&command.request)) {
        std::optional deferred(std::move(command.response));
        auto reply = enqueue({*legacy, {}}, command.context, &deferred);
        if (std::holds_alternative<ControlError>(reply))
            deferred->set_value(std::move(reply));
        return;
    }
    auto reply = std::visit([&](const auto& request) -> ControlReply {
        using Request = std::decay_t<decltype(request)>;
        if constexpr (std::is_same_v<Request, StepAndCapture>) {
            return ControlError{"Unexpected render request"};
        } else if constexpr (std::is_same_v<Request, StartRenderJob>) {
            return enqueue(request, command.context);
        } else {
            if constexpr (std::is_same_v<Request, LoadExperiment> || std::is_same_v<Request, ReloadExperiment> ||
                          std::is_same_v<Request, SetParams> || std::is_same_v<Request, SetCamera> ||
                          std::is_same_v<Request, SceneCommand>) {
                if (jobs_.pending())
                    return ControlError{"Render job owns the experiment", "job_busy", jobs_.front()->info.id};
            }
            return perform(request);
        }
    }, command.request);
    observe(command, reply);
    command.response.set_value(std::move(reply));
}

LoadResult EngineControl::loadResult(bool success) const {
    LoadResult result{success, report_.experiment, {}, report_.shaderErrors, !success && runtime_.active()};
    for (const auto& pass : report_.passes)
        result.passes.push_back(pass.name);
    return result;
}

ControlReply EngineControl::perform(const LoadExperiment& request) {
    if (interactiveEditor_ && interactiveEditor_->awaitingLeaveDecision())
        return ControlError{"Resolve the unsaved-scene dialog in the editor before loading."};
    if (const auto* doc = runtime_.scene(); protectUnsaved_ && doc) {
        const auto& bus = doc->commands;
        if (bus.dirty_since_save() || bus.previewing(PreviewSource::inspector) || bus.previewing(PreviewSource::gizmo))
            return ControlError{"Scene has unsaved changes. Finish any active edit and call scene_command with op save before loading."};
    }
    auto path = shaderPathFromUtf8(request.path);
    if (project_ && path.is_relative())
        path = project_->root / path;
    path = std::filesystem::absolute(path).lexically_normal();
    const auto success = runtime_.load(path);
    const auto validation = report_.validationCount();
    if (success && report_.headless)
        renderer_.draw(runtime_, nullptr, stepDelta, nullptr, nullptr, false, false, runtime_.experiment().neural());
    auto result = loadResult(success);
    result.subject = pathText(success ? runtime_.path() : path);
    if (success && report_.headless)
        result.cleanFrame = report_.validationCount() == validation && report_.shaderErrors.empty();
    return result;
}

ControlReply EngineControl::perform(const ReloadExperiment& request) {
    auto result = loadResult(runtime_.reload(true, request.reloadAssets));
    result.subject = pathText(runtime_.path());
    return result;
}

ControlReply EngineControl::perform(const GetState& request) {
    SceneState result;
    if (project_)
        result.project = ProjectState{project_->name, pathText(project_->root)};
    result.resolution = {report_.width, report_.height};
    result.errors = report_.shaderErrors;
    result.fallback = !result.errors.empty() && runtime_.active();
    result.generation = runtime_.generation();
    if (!runtime_.active())
        return result;
    const auto& experiment = runtime_.experiment();
    result.experiment = experiment.name;
    result.frame = experiment.frame();
    result.camera = cameraState(experiment.camera);
    const auto selected = [&](std::string_view section) {
        return request.sections.empty() || std::ranges::find(request.sections, section) != request.sections.end();
    };
    if (auto* document = runtime_.scene(); request.includeScene && document && selected("scene")) {
        auto& scene = document->scene;
        auto& snapshot = result.scene.emplace(EcsState{pathText(document->path), document->commands.dirty_since_save(),
            document->commands.undoDepth(), document->commands.redoDepth(), {}});
        scene.update_world_transforms();
        for (const auto& id : scene.orderedIds())
            if (request.entities.empty() || std::ranges::find(request.entities, id) != request.entities.end())
                snapshot.entities.push_back({scene.entity(id), glm::vec3(scene.world(id).world_matrix[3])});
    }
    for (const auto& [name, texture] : experiment.resources().textures)
        result.textures.push_back({name, {texture->extent.width, texture->extent.height},
                                   std::string(textureFormat(texture->format)), texture->levels});
    for (const auto& [name, buffer] : experiment.resources().buffers)
        result.buffers.push_back({name, buffer.count, buffer.stride, buffer.source});
    for (const auto& pass : experiment.passes) {
        if (!selected("params") || (!request.passes.empty() &&
            std::ranges::find(request.passes, pass->name) == request.passes.end()))
            continue;
        auto& snapshot = result.passes.emplace_back(PassState{pass->name, {}});
        for (const auto& member : pass->layout.members)
            snapshot.params.push_back({member.name, paramType(member.kind), pass->value(member)});
    }
    return result;
}

ControlReply EngineControl::perform(const SceneCommand& request) {
    auto* document = runtime_.scene();
    if (!document)
        return ControlError{"No ECS scene is loaded"};
    auto& bus = document->commands;
    std::vector<std::string> created;
    try {
        if (const auto* ops = std::get_if<BatchCommand>(&request)) {
            created = bus.execute(*ops);
        } else if (std::holds_alternative<SceneUndo>(request)) {
            if (!bus.undo())
                return ControlError{"Nothing to undo"};
        } else if (std::holds_alternative<SceneRedo>(request)) {
            if (!bus.redo())
                return ControlError{"Nothing to redo"};
        } else {
            const auto& save = std::get<SceneSave>(request);
            auto path = save.path ? pathFromText(*save.path) : document->path;
            if (save.path && project_ && path.is_relative())
                path = project_->root / path;
            save_scene(*document, path);
        }
        return SceneCommandResult{bus.dirty_since_save(), bus.undoDepth(), bus.redoDepth(), std::move(created)};
    } catch (const std::exception& error) {
        return ControlError{error.what()};
    }
}

ControlReply EngineControl::perform(const SetParams& request) {
    if (!runtime_.active())
        return ControlError{"No active experiment"};
    auto& passes = runtime_.experiment().passes;
    const auto pass = std::ranges::find_if(passes, [&](const auto& item) { return item->name == request.pass; });
    if (pass == passes.end())
        return ControlError{"Unknown pass: " + request.pass};

    ParamsResult result;
    auto& active = **pass;
    for (const auto& [name, value] : request.values) {
        const auto member = std::ranges::find(active.layout.members, name, &ParamMember::name);
        if (member == active.layout.members.end())
            result.invalid.emplace(name, "Unknown parameter");
        else if (!active.set(*member, value))
            result.invalid.emplace(name, "Expected " + std::string(paramType(member->kind)));
        else
            result.applied.push_back(name);
    }
    if (!result.applied.empty())
        runtime_.experiment().invalidate();
    return result;
}

ControlReply EngineControl::perform(const SetCamera& request) {
    if (!runtime_.active())
        return ControlError{"No active experiment"};
    auto& camera = runtime_.experiment().camera;
    auto config = camera.state();
    if (request.pos)
        config.position = position(*request.pos);
    if (request.target)
        config.target = position(*request.target);
    if (request.fov)
        config.fovDegrees = *request.fov;
    if (request.mode)
        config.mode = *request.mode == "orbit" ? CameraMode::orbit : CameraMode::free;

    try {
        camera.update(config);
        return cameraState(camera);
    } catch (const std::runtime_error& error) {
        return ControlError{error.what()};
    }
}

ControlReply EngineControl::perform(const GetNeuralMetrics&) {
    if (!runtime_.active() || !runtime_.experiment().neural())
        return ControlError{"No neural experiment loaded", "no_neural_model"};
    auto& experiment = runtime_.experiment();
    if (!experiment.metrics)
        renderer_.draw(runtime_, nullptr, stepDelta, nullptr, nullptr, false, false, true);
    return JsonResult{std::make_shared<nlohmann::json>(experiment.metrics.value().compact())};
}

ControlReply EngineControl::perform(const GetGpuTimings&) {
    const auto snapshot = runtime_.active() ? runtime_.experiment().profiler.snapshot() : GpuTimingSnapshot{};
    return TimingResult{snapshot, report_.validationErrors(), report_.validationDetails(), report_.validationCount()};
}

ControlReply EngineControl::perform(const GetJob& request) { return jobs_.get(request.id); }
ControlReply EngineControl::perform(const CancelJob& request) { return jobs_.cancel(request.id); }
ControlReply EngineControl::perform(const SessionContext&) { return JsonResult{std::make_shared<nlohmann::json>(
    nlohmann::json{{"status", "ok"}})}; }
ControlReply EngineControl::perform(const GetSessionMetrics&) {
    return JsonResult{std::make_shared<nlohmann::json>(report_.telemetry ? report_.telemetry->summary() :
        nlohmann::json{{"enabled", false}, {"jsonl_path", nullptr}})};
}
}
