#pragma once
#include "editor/EditorActions.hpp"
#include <chrono>
#include "editor/EditorLayout.hpp"

namespace vsb {
class Experiment;
struct SceneEditor;
struct ImGuiViewportRect { float x, y, width, height; };

class ViewportPanel {
public:
    void draw(Experiment* experiment, std::uint64_t texture, float delta, bool& visible,
              ViewportState& state, std::optional<EditorAction>& action, SceneEditor& editor);
    void resetSceneInput();

private:
    enum class Gesture { none, pick, orbit, pan, free };
    std::array<std::uint32_t, 2> candidate_{};
    std::chrono::steady_clock::time_point changed_{};
    bool sizeSent_ = false;
    Gesture gesture_ = Gesture::none;
    int gestureButton_ = -1;
    bool snap_ = false;
    float increments_[3]{1.f, 15.f, .1f};
    glm::vec2 press_{};
    bool local_ = true;
    bool hadGizmoPreview_ = false;
    std::string gizmoEntity_;
    bool gizmo(SceneEditor& editor, Experiment& experiment, ImGuiViewportRect rect, bool canStart);
    void sceneToolbar(SceneEditor& editor, bool compact);
    bool toolbar(Experiment&, SceneEditor&, ViewportState&, std::optional<EditorAction>&, float);
    OverlayOptions overlays_;
    bool overlay(Experiment&, SceneEditor&, ImGuiViewportRect, bool interactive);
    void imageInput(Experiment& experiment, SceneEditor& editor, ImGuiViewportRect rect, float delta);
    void clearGesture();
};
}
