#pragma once
#include "editor/EditorWorkspace.hpp"
#include "editor/ProjectHubPanel.hpp"
#include <utility>

namespace vsb {
class EditorApp {
public:
    EditorApp(SDL_Window* window, const std::filesystem::path& config, std::optional<Project>& project, Report& report);
    void start(SandboxRuntime& runtime, const std::filesystem::path& experiment);
    void update(SandboxRuntime& runtime);
    void draw(SandboxRuntime& runtime, const TcpStatus* listener, bool mcp, std::uint64_t texture, float delta);
    std::filesystem::path takeCapture() { return std::exchange(capture_, {}); }
    ViewportState& viewport() { return workspace_.viewport; }
    bool exiting() const { return exiting_; }
    void save();

private:
    void handle(SandboxRuntime& runtime, const EditorAction& action);
    void hub(SandboxRuntime& runtime, ProjectHubPanel::Focus focus);
    void enterWorkspace(SandboxRuntime& runtime, const std::filesystem::path& experiment);
    std::filesystem::path capturePath() const;

    SDL_Window* window_;
    ProjectManager manager_;
    std::optional<Project>& project_;
    Report& report_;
    ProjectHubPanel hub_;
    EditorWorkspace workspace_;
    std::optional<EditorAction> action_;
    std::filesystem::path capture_;
    bool inWorkspace_ = false;
    bool exiting_ = false;
};
}
