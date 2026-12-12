#pragma once
#include "editor/EditorWorkspace.hpp"
#include "editor/ProjectHubPanel.hpp"
#include <utility>

namespace vsb {
class EditorApp {
public:
    EditorApp(SDL_Window* window, const std::filesystem::path& config, std::optional<Project>& project,
              Report& report, bool protectUnsaved);
    void start(SandboxRuntime& runtime, const std::filesystem::path& experiment, const std::filesystem::path& project);
    void update(SandboxRuntime& runtime);
    void draw(SandboxRuntime& runtime, const TcpStatus* listener, bool mcp, std::uint64_t texture, ThumbnailSource& previews, float delta);
    void requestClose();
    void suspendViewport(SandboxRuntime& runtime);
    std::filesystem::path takeCapture() { return std::exchange(capture_, {}); }
    ViewportState& viewport() { return workspace_.viewport; }
    bool exiting() const { return exiting_; }
    bool awaitingLeaveDecision() const { return pendingLeave_.has_value(); }
    void save();

private:
    enum class LeaveDecision { save, discard, cancel };
    void handle(SandboxRuntime& runtime, const EditorAction& action);
    void drawUnsaved(SandboxRuntime& runtime);
    void hub(SandboxRuntime& runtime, ProjectHubPanel::Focus focus);
    void enterWorkspace(const std::filesystem::path& experiment);
    void showLoadFailure(SandboxRuntime& runtime, EditorAction retry, std::string message);
    std::filesystem::path capturePath() const;

    SDL_Window* window_;
    ProjectManager manager_;
    std::optional<Project>& project_;
    Report& report_;
    ProjectHubPanel hub_;
    EditorWorkspace workspace_;
    std::optional<EditorAction> action_;
    std::optional<EditorAction> pendingLeave_;
    std::optional<LeaveDecision> leaveDecision_;
    std::string saveError_;
    std::filesystem::path capture_;
    bool protectUnsaved_;
    bool inWorkspace_ = false;
    bool exiting_ = false;
};
}
