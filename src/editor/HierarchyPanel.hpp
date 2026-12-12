#pragma once
#include <unordered_set>
#include "editor/SceneEditor.hpp"

namespace vsb {
class HierarchyPanel {
public:
    void draw(SceneEditor& editor);

private:
    void node(SceneEditor& editor, const std::string& id);
    void acceptDrop(std::string parent);
    std::optional<SceneOp> pending_;
    BatchCommand visibility_;
    std::string duplicate_;
    std::string filter_, rename_;
    std::unordered_set<std::string> matches_;
    std::string name_;
    bool focusRename_ = false;
};
}
