#pragma once
#include "editor/EditorActions.hpp"
#include "editor/ProjectManager.hpp"
#include <memory>

struct SDL_Window;

namespace vsb {
struct TcpStatus;
class ProjectHubPanel {
public:
    enum class Focus { none, create, open, scene };
    void enter(const ProjectManager& manager, Focus focus);
    void draw(SDL_Window* window, const ProjectManager& manager, const TcpStatus* listener, bool mcp,
              std::optional<EditorAction>& action);
    void showError(std::string message, std::optional<EditorAction> retry = {});

private:
    struct FolderDialog;
    void browse(SDL_Window* window, Focus kind);
    void consumeDialog(std::optional<EditorAction>& action);
    void drawRecent(const ProjectManager& manager, std::optional<EditorAction>& action);
    void drawActions(SDL_Window* window, std::optional<EditorAction>& action);

    std::shared_ptr<FolderDialog> dialog_;
    std::vector<RecentProject> recent_;
    std::vector<std::filesystem::path> standalone_;
    std::filesystem::path selected_;
    std::array<char, 256> name_{}, search_{};
    std::array<char, 4096> parent_{}, open_{};
    int template_ = 0;
    Focus focus_ = Focus::none;
    std::string error_;
    std::optional<EditorAction> retry_;
    bool showMcp_ = false;
};
}
