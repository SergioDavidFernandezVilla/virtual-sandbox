#pragma once
#include "editor/EditorActions.hpp"
#include <chrono>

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
    std::array<std::uint32_t, 2> candidate_{};
    std::chrono::steady_clock::time_point changed_{};
    bool sizeSent_ = false;
    bool dragging_[3]{};
    int gizmoMode_ = 1;
    bool local_ = true;
    bool picking_ = false;
    bool orbiting_ = false;
    bool hadGizmoPreview_ = false;
    std::string gizmoEntity_;
    bool gizmo(SceneEditor& editor, Experiment& experiment, ImGuiViewportRect rect);
    void sceneToolbar(SceneEditor& editor);
    void sceneShortcuts(SceneEditor& editor);
};
}
