#include "editor/ProjectHubPanel.hpp"
#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include "editor/AssetOps.hpp"
#include "editor/ConsolePanel.hpp"
#include "editor/EditorTheme.hpp"
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <imgui.h>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <utility>

namespace vsb {
namespace fs = std::filesystem;
namespace {
void section(const char* label) {
    ImGui::SeparatorText(label);
}

void field(const char* label, char* buffer, std::size_t size, float width = -FLT_MIN) {
    ImGui::SetNextItemWidth(width);
    ImGui::InputTextWithHint((std::string("##") + label).c_str(), label, buffer, size);
}

void actionColor() {
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_Header));
}
}

struct ProjectHubPanel::FolderDialog {
    Focus kind = Focus::none;
    std::string initial;
    std::mutex mutex;
    bool done = false;
    std::string path;
    std::string error;

    static void SDLCALL complete(void* userdata, const char* const* files, int) {
        const std::unique_ptr<std::shared_ptr<FolderDialog>> hold(
            static_cast<std::shared_ptr<FolderDialog>*>(userdata));
        auto& dialog = **hold;
        const std::scoped_lock lock(dialog.mutex);
        if (!files)
            dialog.error = SDL_GetError();
        else if (*files)
            dialog.path = *files;
        dialog.done = true;
    }
};

void ProjectHubPanel::enter(const ProjectManager& manager, Focus focus) {
    focus_ = focus;
    error_.clear();
    retry_.reset();
    if (!parent_[0])
        std::snprintf(parent_.data(), parent_.size(), "%s", pathText(fs::current_path()).c_str());
    try {
        recent_ = manager.recent();
    } catch (const std::exception& error) {
        recent_.clear();
        error_ = error.what();
    }
    standalone_.clear();
    std::error_code error;
    auto root = pathFromText(VSB_EXPERIMENTS_DIR);
    if (!fs::is_directory(root, error))
        root = fs::current_path() / "experiments";
    fs::directory_iterator it(root, error), end;
    for (; it != end && !error; it.increment(error)) {
        std::error_code typeError;
        if (!it->is_directory(typeError))
            continue;
        fs::directory_iterator candidate(it->path(), typeError);
        for (; candidate != end && !typeError; candidate.increment(typeError)) {
            const auto& path = candidate->path();
            if ((path.filename() == "experiment.toml" ||
                (path.filename() != "project.vsb.toml" && isScenePath(path))) && candidate->is_regular_file(typeError))
                standalone_.push_back(path);
        }
    }
    std::ranges::sort(standalone_);
}

void ProjectHubPanel::showError(std::string message, std::optional<EditorAction> retry) {
    error_ = std::move(message);
    retry_ = std::move(retry);
}

void ProjectHubPanel::browse(SDL_Window* window, Focus kind) {
    auto dialog = std::make_shared<FolderDialog>();
    dialog->kind = kind;
    dialog->initial = kind == Focus::open ? open_.data() : parent_.data();
    dialog_ = dialog;
    auto* userdata = new std::shared_ptr<FolderDialog>(std::move(dialog));
    const auto* initial = dialog_->initial.empty() ? nullptr : dialog_->initial.c_str();
    if (kind == Focus::scene) {
        static constexpr SDL_DialogFileFilter filters[] = {{"TOML files (.vsb.toml scenes)", "toml"}};
        SDL_ShowOpenFileDialog(FolderDialog::complete, userdata, window, filters, 1, initial, false);
    } else {
        SDL_ShowOpenFolderDialog(FolderDialog::complete, userdata, window, initial, false);
    }
}

void ProjectHubPanel::consumeDialog(std::optional<EditorAction>& action) {
    const auto dialog = dialog_;
    if (!dialog)
        return;
    const std::scoped_lock lock(dialog->mutex);
    if (!dialog->done)
        return;
    dialog_.reset();
    if (!dialog->error.empty())
        showError(dialog->error);
    if (dialog->path.empty())
        return;
    if (dialog->kind == Focus::scene) {
        const auto path = pathFromText(dialog->path);
        if (!isScenePath(path) || path.filename() == "project.vsb.toml")
            showError("Select a scene file ending in .vsb.toml. Open project manifests by folder.");
        else
            action = EditorAction{EditorActionKind::standalone, path};
    } else if (dialog->kind == Focus::create)
        std::snprintf(parent_.data(), parent_.size(), "%s", dialog->path.c_str());
    else {
        std::snprintf(open_.data(), open_.size(), "%s", dialog->path.c_str());
        action = EditorAction{EditorActionKind::openProject, pathFromText(dialog->path)};
    }
}

void ProjectHubPanel::drawRecent(const ProjectManager& manager, std::optional<EditorAction>& action) {
    section("Recent Projects");
    field("Search by name or path", search_.data(), search_.size());
    const ImGuiTextFilter filter(search_.data());
    using editorTheme::units;
    const auto height = std::clamp(ImGui::GetContentRegionAvail().y - units(45), units(110), units(420));
    bool available = false;
    if (ImGui::BeginChild("recent-projects", {0, height}, ImGuiChildFlags_Borders)) {
        if (recent_.empty()) {
            ImGui::TextDisabled("Opened projects will appear here.");
            if (ImGui::SmallButton("Create a project"))
                focus_ = Focus::create;
            if (ImGui::SmallButton("Open a project"))
                focus_ = Focus::open;
        }
        bool matched = false;
        for (const auto& project : recent_) {
            const auto path = pathText(project.root);
            if (!filter.PassFilter(project.name.c_str()) && !filter.PassFilter(path.c_str()))
                continue;
            matched = true;
            ImGui::PushID(path.c_str());
            if (ImGui::Selectable(project.name.c_str(), selected_ == project.root, ImGuiSelectableFlags_AllowDoubleClick)) {
                selected_ = project.root;
                if (project.available && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    action = EditorAction{EditorActionKind::openProject, project.root};
            }
            if (project.root == selected_)
                available = project.available;
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                ImGui::SetTooltip("%s", path.c_str());
            const auto shortened = path.size() > 48 ? ".../" + pathText(project.root.parent_path().filename()) +
                "/" + pathText(project.root.filename()) : path;
            ImGui::TextDisabled("%s%s", project.available ? "" : "Missing  |  ", shortened.c_str());
            ImGui::Spacing();
            ImGui::PopID();
        }
        if (!matched && !recent_.empty()) {
            ImGui::TextDisabled("No projects match your search.");
            if (ImGui::SmallButton("Clear search"))
                search_.fill(0);
        }
    }
    ImGui::EndChild();
    ImGui::BeginDisabled(!available);
    if (ImGui::Button("Open"))
        action = EditorAction{EditorActionKind::openProject, selected_};
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(selected_.empty());
    if (ImGui::Button("Remove from list")) {
        try {
            manager.forget(selected_);
            recent_ = manager.recent();
            selected_.clear();
        } catch (const std::exception& error) {
            error_ = error.what();
        }
    }
    ImGui::EndDisabled();
}

void ProjectHubPanel::drawActions(SDL_Window* window, std::optional<EditorAction>& action) {
    const auto focus = std::exchange(focus_, Focus::none);
    section("Create New Project");
    if (focus == Focus::create)
        ImGui::SetKeyboardFocusHere();
    field("Project name", name_.data(), name_.size());
    const float browseWidth = ImGui::CalcTextSize("Browse...").x + 2 * ImGui::GetStyle().FramePadding.x;
    field("Parent folder", parent_.data(), parent_.size(), -browseWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::SameLine();
    ImGui::BeginDisabled(dialog_ != nullptr);
    if (ImGui::Button("Browse..."))
        browse(window, Focus::create);
    ImGui::EndDisabled();
    ImGui::SetNextItemWidth(-FLT_MIN);
    const auto& choice = projectTemplates[static_cast<std::size_t>(template_)];
    if (ImGui::BeginCombo("##template", choice.label)) {
        for (std::size_t i = 0; i < projectTemplates.size(); ++i)
            if (ImGui::Selectable(projectTemplates[i].label, i == static_cast<std::size_t>(template_)))
                template_ = static_cast<int>(i);
        ImGui::EndCombo();
    }
    ImGui::TextWrapped("%s", choice.description);
    ImGui::BeginDisabled(!name_[0] || !parent_[0] || dialog_ != nullptr);
    actionColor();
    if (ImGui::Button("Create & Open")) {
        if (!AssetOps::validName(name_.data()))
            showError("Use a project name that is also a valid folder name.");
        else
            action = EditorAction{EditorActionKind::createProject,
                pathFromText(parent_.data()) / pathFromText(name_.data()), name_.data(), choice.type};
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();

    ImGui::Spacing();
    section("Open Existing Project");
    if (focus == Focus::open)
        ImGui::SetKeyboardFocusHere();
    field("Paste project folder path", open_.data(), open_.size());
    ImGui::BeginDisabled(dialog_ != nullptr);
    if (ImGui::Button("Open Folder..."))
        browse(window, Focus::open);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!open_[0] || dialog_ != nullptr);
    if (ImGui::Button("Open Path"))
        action = EditorAction{EditorActionKind::openProject, pathFromText(open_.data())};
    ImGui::EndDisabled();

    ImGui::Spacing();
    section("Quick Open Standalone");
    ImGui::BeginDisabled(dialog_ != nullptr);
    if (ImGui::Button("Open Scene..."))
        browse(window, Focus::scene);
    ImGui::EndDisabled();
    if (standalone_.empty())
        ImGui::TextDisabled("No bundled experiments found.");
    for (const auto& experiment : standalone_) {
        const auto label = pathText(experiment.parent_path().filename()) + " / " + pathText(experiment.filename());
        ImGui::PushID(pathText(experiment).c_str());
        if (ImGui::Selectable(label.c_str(), false, dialog_ ? ImGuiSelectableFlags_Disabled : 0))
            action = EditorAction{EditorActionKind::standalone, experiment};
        ImGui::PopID();
    }
}

void ProjectHubPanel::draw(SDL_Window* window, const ProjectManager& manager, const TcpStatus* listener, bool mcp,
                           std::optional<EditorAction>& action) {
    consumeDialog(action);
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    using editorTheme::units;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{units(22), units(18)});
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("Project Hub", nullptr, flags)) {
        ImGui::PushFont(editorTheme::headingFont());
        ImGui::TextUnformatted("Project Hub");
        ImGui::PopFont();
        ImGui::TextDisabled("virtualSandbox 0.6");
        ImGui::SameLine();
        const auto mcpLabel = mcpStatusText(listener, mcp) + "###mcp-status";
        if (editorTheme::statusButton(mcpLabel.c_str(), mcpStatusColor(listener, mcp)))
            showMcp_ = !showMcp_;
        if (showMcp_)
            drawMcpDetails(listener, mcp);
        ImGui::Separator();
        if (!error_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, editorTheme::error);
            ImGui::TextWrapped("%s", error_.c_str());
            ImGui::PopStyleColor();
            if (retry_ && ImGui::SmallButton("Retry"))
                action = *retry_;
            if (retry_)
                ImGui::SameLine();
            if (ImGui::SmallButton("Copy error"))
                ImGui::SetClipboardText(error_.c_str());
        }
        if (ImGui::GetContentRegionAvail().x >= units(690) && ImGui::BeginTable("hub-columns", 2,
                ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Recent", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthStretch, 1.15f);
            ImGui::TableNextColumn();
            drawRecent(manager, action);
            ImGui::TableNextColumn();
            drawActions(window, action);
            ImGui::EndTable();
        } else {
            drawActions(window, action);
            drawRecent(manager, action);
        }
    }
    ImGui::End();
    ImGui::PopStyleVar();
}
}
