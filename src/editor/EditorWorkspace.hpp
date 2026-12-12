#pragma once
#include "editor/ConsolePanel.hpp"
#include "editor/ContentBrowserPanel.hpp"
#include "editor/InspectorPanel.hpp"
#include "editor/ViewportPanel.hpp"

namespace vsb {
struct Project;
class SandboxRuntime;
struct RuntimeIssue;

class EditorWorkspace {
public:
    void enter(const Project* project, const std::filesystem::path& config, const std::filesystem::path& experiment);
    void syncRoot(const Project* project, const std::filesystem::path& experiment);
    void save(Report& report);
    void suspendViewport(SceneDocument* document);
    void draw(const Project* project, SandboxRuntime& runtime, Report& report, const TcpStatus* listener,
        bool mcp, std::uint64_t texture, ThumbnailSource& previews, float delta, std::optional<EditorAction>& action);

    ViewportState viewport;
    void transport(SandboxRuntime& runtime, Transport command);

private:
    static constexpr const char* panels[] = {"Viewport", "Outliner", "Inspector", "Assets", "Console", "Shader Errors", "Pipeline & Profiler", "MCP"};
    void menu(const Report& report, Experiment* experiment, const std::string& title, const RuntimeIssue* issue, const TcpStatus* listener,
              bool mcp, std::optional<EditorAction>& action);
    void dockspace();
    void showTray(int panel);

    std::filesystem::path layout_;
    ViewportPanel viewportPanel_;
    ContentBrowserPanel browser_;
    InspectorPanel inspector_;
    SceneEditor scene_;
    std::shared_ptr<SceneDocument> neuralEditHistory_;
    ConsolePanel console_;
    std::array<bool, PanelCount> visible_{};
    bool buildLayout_ = false;
    bool saveRequested_ = false;
    bool trayCollapsed_ = false;
    bool selectTray_ = false;
    int trayTab_ = Assets;
    bool hadIssue_ = false;
    double recoveredUntil_ = 0;
};
}
