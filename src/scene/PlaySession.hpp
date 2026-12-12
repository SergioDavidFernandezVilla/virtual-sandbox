#pragma once
#include "scene/SceneSerializer.hpp"
#include "core/ParamValue.hpp"
#include <map>

namespace vsb {
enum class Playback { edit, play, paused };
enum class Transport { none, start, pause, resume, step, stop };
using Parameters = std::map<std::string, std::map<std::string, ParamValue>>;
struct EditSnapshot {
    Parameters parameters;
    CameraConfig camera;
    Camera2D view;
    std::string selection;
    bool view2D = false;
};

class PlaySession {
public:
    static std::unique_ptr<SceneDocument> copy(const SceneDocument* source);
    void start(std::unique_ptr<SceneDocument>& active, std::unique_ptr<SceneDocument> candidate, EditSnapshot snapshot);
    EditSnapshot stop(std::unique_ptr<SceneDocument>& active);
    void transport(Transport command);
    Playback mode() const { return mode_; }
    bool active() const { return mode_ != Playback::edit; }
    bool stepping() const { return step_; }
    bool advance() const { return mode_ == Playback::play || step_; }
    void recorded() { step_ = false; }

private:
    Playback mode_ = Playback::edit;
    bool step_ = false;
    std::unique_ptr<SceneDocument> original_;
    EditSnapshot saved_;
};
}
