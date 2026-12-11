#include "rhi/EngineControl.hpp"
#include "control/ControlQueue.hpp"
#include "core/PathText.hpp"
#include "editor/EditorApp.hpp"
#include "rhi/FrameRenderer.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <SDL3/SDL_events.h>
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

void EngineControl::process(ControlCommand& command) {
    auto reply = std::visit([this](const auto& request) { return perform(request); }, command.request);
    command.response.set_value(std::move(reply));
}

LoadResult EngineControl::loadResult(bool success) const {
    LoadResult result{success, report_.experiment, {}, report_.shaderErrors};
    for (const auto& pass : report_.passes)
        result.passes.push_back(pass.name);
    return result;
}

ControlReply EngineControl::perform(const LoadExperiment& request) {
    if (interactiveEditor_ && interactiveEditor_->awaitingLeaveDecision())
        return ControlError{"Resolve the unsaved-scene dialog in the editor before loading."};
    if (const auto* doc = runtime_.scene(); interactiveEditor_ && doc) {
        const auto& bus = doc->commands;
        if (bus.dirty_since_save() || bus.previewing(PreviewSource::inspector) || bus.previewing(PreviewSource::gizmo))
            return ControlError{"Scene has unsaved changes. Finish any active edit and call scene_command with op save before loading."};
    }
    auto path = shaderPathFromUtf8(request.path);
    if (project_ && path.is_relative())
        path = project_->root / path;
    const auto success = runtime_.load(std::filesystem::absolute(path).lexically_normal());
    if (success && report_.headless)
        renderer_.draw(runtime_, nullptr, stepDelta);
    return loadResult(success);
}

ControlReply EngineControl::perform(const ReloadExperiment& request) {
    return loadResult(runtime_.reload(true, request.reloadAssets));
}

ControlReply EngineControl::perform(const GetState& request) {
    SceneState result;
    if (project_)
        result.project = ProjectState{project_->name, pathText(project_->root)};
    result.resolution = {report_.width, report_.height};
    result.errors = report_.shaderErrors;
    if (!runtime_.active())
        return result;
    const auto& experiment = runtime_.experiment();
    result.experiment = experiment.name;
    result.frame = experiment.frame();
    result.camera = cameraState(experiment.camera);
    if (auto* document = runtime_.scene(); request.includeScene && document) {
        auto& scene = document->scene;
        auto& snapshot = result.scene.emplace(EcsState{pathText(document->path), document->commands.dirty_since_save(),
            document->commands.undoDepth(), document->commands.redoDepth(), {}});
        scene.update_world_transforms();
        for (const auto& id : scene.orderedIds())
            snapshot.entities.push_back({scene.entity(id), glm::vec3(scene.world(id).world_matrix[3])});
    }
    for (const auto& [name, texture] : experiment.resources().textures)
        result.textures.push_back({name, {texture->extent.width, texture->extent.height},
                                   std::string(textureFormat(texture->format)), texture->levels});
    for (const auto& [name, buffer] : experiment.resources().buffers)
        result.buffers.push_back({name, buffer.count, buffer.stride, buffer.source});
    for (const auto& pass : experiment.passes) {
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

ControlReply EngineControl::perform(const StepAndCapture& request) {
    if (!runtime_.active())
        return ControlError{"No active experiment"};
    auto& experiment = runtime_.experiment();
    std::optional<std::filesystem::path> path;
    std::unique_ptr<Readback> readback;
    if (request.out) {
        try {
            path = shaderPathFromUtf8(*request.out);
            readback = std::make_unique<Readback>(gpu_.allocator, experiment.draw.extent);
        } catch (const std::exception& error) {
            return ControlError{error.what()};
        }
    }
    if (request.resetSim)
        experiment.resetSimulation();
    for (std::uint32_t i = 0; i < request.frames; ++i) {
        if (control_ && control_->stopped())
            return ControlError{"Engine is stopping"};
        if (!report_.headless) {
            SDL_PumpEvents();
            if (SDL_HasEvent(SDL_EVENT_QUIT) || SDL_HasEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED))
                return ControlError{"Window is closing"};
        }
        renderer_.draw(runtime_, nullptr, stepDelta, i + 1 == request.frames ? readback.get() : nullptr);
    }
    if (readback) {
        try {
            readback->save(*path);
            report_.output = *path;
        } catch (const std::exception& error) {
            return ControlError{error.what()};
        }
    }
    return CaptureResult{experiment.frame(), request.out, experiment.profiler.last(), report_.validationErrors()};
}

ControlReply EngineControl::perform(const GetGpuTimings&) {
    const auto snapshot = runtime_.active() ? runtime_.experiment().profiler.snapshot() : GpuTimingSnapshot{};
    return TimingResult{snapshot, report_.validationErrors()};
}
}
