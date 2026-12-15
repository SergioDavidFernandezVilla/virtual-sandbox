#include "rhi/EngineControl.hpp"
#include "control/ControlQueue.hpp"
#include "core/Telemetry.hpp"
#include "core/PathText.hpp"
#include "rhi/FrameRenderer.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <algorithm>

namespace vsb {
namespace {
SetParams currentValues(const ExperimentPass& pass, const SetParams& patch) {
    SetParams previous{patch.pass, {}};
    for (const auto& member : pass.layout.members)
        if (patch.values.contains(member.name))
            previous.values.emplace(member.name, pass.value(member));
    return previous;
}
}

ControlReply EngineControl::enqueue(StartRenderJob request, RequestContext context,
                                   std::optional<std::promise<ControlReply>>* legacy) {
    if (!runtime_.active())
        return ControlError{"No active experiment"};
    return jobs_.enqueue(std::move(request), std::move(context), runtime_.generation(), legacy);
}

EngineControl::Boundary EngineControl::boundary() {
    const auto& experiment = runtime_.experiment();
    const auto* document = runtime_.scene();
    Boundary result{experiment.camera.state(), experiment.view2D, {}, experiment.frame(), experiment.resetRevision(),
                    document ? document->scene.revision() : 0};
    for (const auto& pass : experiment.passes)
        for (const auto& member : pass->layout.members)
            result.params.push_back(pass->value(member));
    return result;
}

bool EngineControl::tickJob() {
    if (control_ && control_->stopped())
        stopJobs();
    if (!jobs_.pending())
        return false;
    jobs_.advance([&](const auto& work) { return renderJob(work); });
    return true;
}

std::optional<CaptureResult> EngineControl::renderJob(const RenderJobs::Work& work) {
    if (!runtime_.active() || work.generation != runtime_.generation())
        throw std::runtime_error("Experiment changed while the job was queued or running");
    auto& experiment = runtime_.experiment();
    const auto frame = work.info.completed;
    if (frame == 0) {
        previousJob_ = work.info.id;
        jobStartStep_ = !work.request.capture.resetSim && experiment.metrics ? experiment.metrics->step : 0;
        jobHostMs_.clear();
        jobGpuMs_.clear();
        for (const auto& step : work.request.sweep) {
            const auto pass = std::ranges::find_if(experiment.passes, [&](const auto& item) {
                return item->name == step.patch.pass;
            });
            if (pass == experiment.passes.end())
                throw std::runtime_error("Unknown sweep pass: " + step.patch.pass);
            const auto previous = currentValues(**pass, step.patch);
            const auto result = perform(step.patch);
            perform(previous);
            if (!std::get<ParamsResult>(result).invalid.empty())
                throw std::runtime_error("Invalid parameter in sweep pass: " + step.patch.pass);
        }
        if (work.request.capture.resetSim)
            experiment.resetSimulation();
    } else if (!previous_ || *previous_ != boundary()) {
        throw std::runtime_error("Editor changed the experiment during the job");
    }
    std::uint32_t first = 0;
    for (const auto& step : work.request.sweep) {
        if (frame == first) {
            perform(step.patch);
            break;
        }
        first += step.frames;
        if (frame < first)
            break;
    }
    const bool last = frame + 1 == work.info.total;
    std::unique_ptr<Readback> readback;
    if (last && work.request.capture.out)
        readback = std::make_unique<Readback>(gpu_.allocator, experiment.draw.extent);
    const auto validationBefore = report_.validationCount();
    const auto start = std::chrono::steady_clock::now();
    renderer_.draw(runtime_, nullptr, 1.0f / 60.0f, readback.get(), nullptr, false, true);
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    previous_ = boundary();
    if (report_.telemetry) {
        if (jobHostMs_.size() < Telemetry::maxFrameSamples) {
            jobHostMs_.push_back(elapsed);
            if (experiment.profiler.timestampsAvailable())
                jobGpuMs_.push_back(experiment.profiler.last().total);
        }
        report_.telemetry->modelFrame(work.context, pathText(runtime_.path()),
            report_.shaderErrors.empty() && report_.validationCount() == validationBefore);
    }
    if (!last)
        return {};
    if (readback) {
        const auto path = shaderPathFromUtf8(*work.request.capture.out);
        readback->save(path);
        report_.output = path;
    }
    return CaptureResult{experiment.frame(), work.request.capture.out, experiment.profiler.last(),
        report_.validationErrors(), report_.validationDetails(), report_.validationCount(), work.info.id};
}

void EngineControl::finishedJob(const RenderJobs::Work& work) {
    if (!report_.telemetry)
        return;
    const bool hadFrames = previousJob_ == work.info.id && work.info.completed != 0;
    const auto gpu = hadFrames && runtime_.active() && work.generation == runtime_.generation()
        ? runtime_.experiment().profiler.last() : GpuFrameTime{};
    report_.telemetry->renderBatch(work.context, work.info.id, report_.experiment, work.info.completed,
        work.info.total, work.info.state == JobState::completed ? "completed" :
            work.info.state == JobState::cancelled ? "cancelled" : "failed", gpu,
        hadFrames ? jobHostMs_ : std::vector<double>{}, hadFrames ? jobGpuMs_ : std::vector<double>{}, gpu_.memoryBudget(),
        hadFrames && runtime_.active() && work.generation == runtime_.generation() ? runtime_.experiment().metrics : std::nullopt,
        gpu_.cooperativeMatrix, hadFrames && runtime_.active() && work.generation == runtime_.generation() &&
            runtime_.experiment().metrics ? runtime_.experiment().metrics->step - jobStartStep_ : 0u);
}

void EngineControl::observe(const ControlCommand& command, const ControlReply& reply) {
    if (!report_.telemetry)
        return;
    if (const auto* result = std::get_if<LoadResult>(&reply)) {
        report_.telemetry->modelInput(command.context, result->subject, !result->ok &&
            std::ranges::any_of(result->errors, [](const auto& error) { return error.code == "shader_compile"; }));
        if (result->cleanFrame)
            report_.telemetry->modelFrame(command.context, result->subject, *result->cleanFrame);
        else if (result->ok && !report_.headless)
            preview_.emplace(command.context, result->subject);
    } else if (std::holds_alternative<CameraState>(reply) || std::holds_alternative<SceneCommandResult>(reply) ||
               (std::holds_alternative<ParamsResult>(reply) && !std::get<ParamsResult>(reply).applied.empty())) {
        report_.telemetry->modelInput(command.context, pathText(runtime_.path()), false, false);
        if (!report_.headless)
            preview_.emplace(command.context, pathText(runtime_.path()));
    }
}

void EngineControl::previewFrame(std::uint64_t validationBefore) {
    if (!preview_ || !report_.telemetry)
        return;
    if (runtime_.active() && preview_->second == pathText(runtime_.path()))
        report_.telemetry->modelFrame(preview_->first, preview_->second,
            report_.shaderErrors.empty() && report_.validationCount() == validationBefore);
    preview_.reset();
}
}
