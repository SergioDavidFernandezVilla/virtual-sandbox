#include "editor/ProjectHubPanel.hpp"
#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include "editor/AssetOps.hpp"
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <imgui.h>
#include <algorithm>
#include <cstdio>
#include <mutex>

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
    bool create = false;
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
            if ((path.filename() == "experiment.toml" || isScenePath(path)) && candidate->is_regular_file(typeError))
                standalone_.push_back(path);
        }
    }
    std::ranges::sort(standalone_);
}

void ProjectHubPanel::browse(SDL_Window* window, bool create) {
    auto dialog = std::make_shared<FolderDialog>();
    dialog->create = create;
    dialog->initial = create ? parent_.data() : open_.data();
    dialog_ = dialog;
    SDL_ShowOpenFolderDialog(FolderDialog::complete, new std::shared_ptr<FolderDialog>(std::move(dialog)),
        window, dialog_->initial.empty() ? nullptr : dialog_->initial.c_str(), false);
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
        error_ = dialog->error;
    if (dialog->path.empty())
        return;
    if (dialog->create)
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
    const auto height = std::clamp(ImGui::GetContentRegionAvail().y - 45.0f, 110.0f, 420.0f);
    bool available = false;
    if (ImGui::BeginChild("recent-projects", {0, height}, ImGuiChildFlags_Borders)) {
        if (recent_.empty())
            ImGui::TextDisabled("Opened projects will appear here.");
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
        if (!matched && !recent_.empty())
            ImGui::TextDisabled("No projects match your search.");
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
    section("Create New Project");
    if (focus_ == Focus::create)
        ImGui::SetKeyboardFocusHere();
    field("Project name", name_.data(), name_.size());
    const float browseWidth = ImGui::CalcTextSize("Browse...").x + 2 * ImGui::GetStyle().FramePadding.x;
    field("Parent folder", parent_.data(), parent_.size(), -browseWidth - ImGui::GetStyle().ItemSpacing.x);
    ImGui::SameLine();
    ImGui::BeginDisabled(dialog_ != nullptr);
    if (ImGui::Button("Browse..."))
        browse(window, true);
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
            error_ = "Use a project name that is also a valid folder name.";
        else
            action = EditorAction{EditorActionKind::createProject,
                pathFromText(parent_.data()) / pathFromText(name_.data()), name_.data(), choice.type};
    }
    ImGui::PopStyleColor();
    ImGui::EndDisabled();

    ImGui::Spacing();
    section("Open Existing Project");
    if (focus_ == Focus::open)
        ImGui::SetKeyboardFocusHere();
    field("Paste project folder path", open_.data(), open_.size());
    ImGui::BeginDisabled(dialog_ != nullptr);
    if (ImGui::Button("Open Folder..."))
        browse(window, false);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!open_[0] || dialog_ != nullptr);
    if (ImGui::Button("Open Path"))
        action = EditorAction{EditorActionKind::openProject, pathFromText(open_.data())};
    ImGui::EndDisabled();
    focus_ = Focus::none;

    ImGui::Spacing();
    section("Quick Open Standalone");
    if (standalone_.empty())
        ImGui::TextDisabled("No bundled experiments found.");
    for (const auto& experiment : standalone_) {
        const auto label = pathText(experiment.parent_path().filename());
        if (ImGui::Selectable(label.c_str()))
            action = EditorAction{EditorActionKind::standalone, experiment};
    }
}

void ProjectHubPanel::draw(SDL_Window* window, const ProjectManager& manager, std::optional<EditorAction>& action) {
    consumeDialog(action);
    const auto* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->Pos);
    ImGui::SetNextWindowSize(viewport->Size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{24, 20});
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoMove;
    if (ImGui::Begin("Project Hub", nullptr, flags)) {
        ImGui::SetWindowFontScale(1.65f);
        ImGui::TextUnformatted("Project Hub");
        ImGui::SetWindowFontScale(1);
        ImGui::TextDisabled("virtualSandbox 0.6");
        ImGui::Separator();
        if (!error_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4{1.0f, 0.65f, 0.56f, 1});
            ImGui::TextWrapped("%s", error_.c_str());
            ImGui::PopStyleColor();
        }
        if (ImGui::GetContentRegionAvail().x >= 690.0f && ImGui::BeginTable("hub-columns", 2,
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
