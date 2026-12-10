#pragma once
#include "editor/SceneEditor.hpp"

namespace vsb {
class HierarchyPanel {
public:
    void draw(SceneEditor& editor);

private:
    void node(SceneEditor& editor, const std::string& id);
    void acceptDrop(std::string parent);
    std::optional<SceneOp> pending_;
    std::string duplicate_;
    std::string rename_;
    std::string name_;
    bool focusRename_ = false;
};
}
