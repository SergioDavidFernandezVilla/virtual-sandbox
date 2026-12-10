#pragma once
#include "editor/ConsolePanel.hpp"
#include "editor/ContentBrowserPanel.hpp"
#include "editor/InspectorPanel.hpp"
#include "editor/ViewportPanel.hpp"

namespace vsb {
struct Project;
class SandboxRuntime;

class EditorWorkspace {
public:
    void enter(const Project* project, const std::filesystem::path& config, const std::filesystem::path& experiment);
    void syncRoot(const Project* project, const std::filesystem::path& experiment);
    void save(Report& report);
    void draw(const Project* project, SandboxRuntime& runtime, Report& report, const TcpStatus* listener,
        bool mcp, std::uint64_t texture, float delta, std::optional<EditorAction>& action);

    ViewportState viewport;

private:
    void menu(Experiment* experiment, const std::string& title, std::optional<EditorAction>& action);
    void dockspace();

    std::filesystem::path layout_;
    ViewportPanel viewportPanel_;
    ContentBrowserPanel browser_;
    InspectorPanel inspector_;
    SceneEditor scene_;
    ConsolePanel console_;
    std::array<bool, 5> visible_{true, true, true, true, true};
    bool buildLayout_ = false;
    bool saveRequested_ = false;
};
}
