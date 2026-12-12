#include "scene/PlaySession.hpp"

namespace vsb {
std::unique_ptr<SceneDocument> PlaySession::copy(const SceneDocument* source) {
    if (!source)
        return {};
    if (source->commands.previewing(PreviewSource::inspector) || source->commands.previewing(PreviewSource::gizmo))
        throw std::logic_error("Finish the current gesture before Play");
    auto doc = std::make_unique<SceneDocument>();
    doc->path = source->path;
    doc->source = source->source;
    doc->pipeline = source->pipeline;
    doc->inlinePipeline = source->inlinePipeline;
    doc->name = source->name;
    doc->resolution = source->resolution;
    doc->camera = source->camera;
    doc->camera2D = source->camera2D;
    doc->renderSettings = source->renderSettings;
    for (const auto& id : source->scene.orderedIds())
        doc->scene.insert(source->scene.entity(id));
    doc->scene.update_world_transforms();
    return doc;
}

void PlaySession::start(std::unique_ptr<SceneDocument>& active, std::unique_ptr<SceneDocument> candidate,
                        EditSnapshot snapshot) {
    if (this->active() || bool(active) != bool(candidate))
        throw std::logic_error("Invalid Play transition");
    saved_ = std::move(snapshot);
    original_ = std::move(active);
    active = std::move(candidate);
    mode_ = Playback::play;
}

EditSnapshot PlaySession::stop(std::unique_ptr<SceneDocument>& active) {
    if (!this->active())
        throw std::logic_error("Stop requires Play");
    active = std::move(original_);
    if (!active || !active->scene.contains(saved_.selection))
        saved_.selection.clear();
    mode_ = Playback::edit;
    step_ = false;
    return std::move(saved_);
}

void PlaySession::transport(Transport command) {
    if (command == Transport::pause && mode_ == Playback::play)
        mode_ = Playback::paused;
    if (mode_ == Playback::paused && command == Transport::step)
        step_ = true;
    if (mode_ == Playback::paused && command == Transport::resume && !step_)
        mode_ = Playback::play;
}
}
