#pragma once
#include "editor/EditorActions.hpp"
#include "editor/HierarchyPanel.hpp"
#include <vector>

namespace vsb {
class Experiment;
class ContentBrowserPanel;

class InspectorPanel {
public:
    void outliner(const std::string& title, Experiment* experiment, SceneEditor& scene, const std::filesystem::path& active,
        const ContentBrowserPanel& browser, bool& visible, std::optional<EditorAction>& action);
    void draw(Experiment* experiment, const ContentBrowserPanel& browser, SceneEditor& scene, bool& visible);

private:
    void spriteInspector(SceneEditor&, SceneEntity&);
    void inspectEntity(SceneEditor& editor);
    void meshInspector(SceneEditor& editor, SceneEntity& entity);
    HierarchyPanel hierarchy_;
    void inspectFile(const std::filesystem::path& root, const std::filesystem::path& selection);
    std::string pass_, error_;
    std::string meshDraft_;
    std::filesystem::path previewPath_;
    std::filesystem::file_time_type previewTime_{};
    std::vector<char> preview_;
};
}
