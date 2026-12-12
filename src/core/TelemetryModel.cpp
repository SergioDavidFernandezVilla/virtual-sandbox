#include "core/Telemetry.hpp"

namespace vsb {
Telemetry::ModelKey Telemetry::modelKey(const RequestContext& context, std::string_view experiment) {
    return {context.client, context.model.session, context.model.model, context.model.task, std::string(experiment)};
}

Telemetry::ModelProgress& Telemetry::progress(const ModelKey& key) {
    if (!models_.contains(key) && models_.size() >= 256)
        models_.erase(models_.begin());
    return models_[key];
}

void Telemetry::modelInput(const RequestContext& context, std::string_view experiment, bool compileFailed,
                           bool compilation) noexcept try {
    const std::scoped_lock lock(mutex_);
    auto& state = progress(modelKey(context, experiment));
    if (compilation && state.compilationFailed) {
        if (retriesByRequest_.size() >= 256)
            retriesByRequest_.erase(retriesByRequest_.begin());
        ++retriesByRequest_[context.request];
        ++retries_;
    }
    if (compilation)
        state.compilationFailed = compileFailed;
    if (state.clean) {
        state.iterations = 0;
        state.clean = false;
    }
    state.dirty = true;
    if (compileFailed) {
        ++state.iterations;
        state.dirty = false;
        emitLocked("model_iteration", context, {{"experiment", experiment}, {"iteration", state.iterations},
                   {"status", "compile_failed"}});
    }
} catch (...) {}

void Telemetry::modelFrame(const RequestContext& context, std::string_view experiment, bool clean) noexcept try {
    const std::scoped_lock lock(mutex_);
    auto& state = progress(modelKey(context, experiment));
    if (!state.dirty && (state.iterations || state.clean))
        return;
    state.dirty = false;
    ++state.iterations;
    const bool firstClean = clean && !state.clean;
    state.clean |= clean;
    if (firstClean) {
        latestIterations_ = state.iterations;
        ++cleanRenders_;
    }
    emitLocked("model_iteration", context, {{"experiment", experiment}, {"iteration", state.iterations},
        {"iterations_to_clean_render", firstClean ? Json(state.iterations) : Json(nullptr)},
        {"status", clean ? "clean" : "render_error"}});
} catch (...) {}
}
