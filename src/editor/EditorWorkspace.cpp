#include "editor/EditorWorkspace.hpp"
#include "core/PathText.hpp"
#include "editor/ProjectManager.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <imgui.h>
#include <imgui_internal.h>

namespace vsb {
namespace fs = std::filesystem;
namespace {
constexpr const char* panels[] = {"Viewport", "Outliner", "Inspector", "Content Browser", "Console & Profiler"};

ImGuiID workspaceId() {
    return ImHashStr("virtualSandbox workspace");
}
}

void EditorWorkspace::enter(const Project* project, const fs::path& config, const fs::path& experiment) {
    layout_ = project ? project->root / ".vsb/layout.ini" : config / "standalone_layout.ini";
    std::error_code error;
    ImGui::ClearIniSettings();
    ImGui::GetIO().WantSaveIniSettings = false;
    buildLayout_ = !fs::is_regular_file(layout_, error);
    if (!buildLayout_) {
        ImGui::LoadIniSettingsFromDisk(pathText(layout_).c_str());
        buildLayout_ = ImGui::DockBuilderGetNode(workspaceId()) == nullptr;
    }
    syncRoot(project, experiment);
    visible_.fill(true);
    viewport = {};
    viewportPanel_ = {};
    inspector_ = {};
    scene_ = {};
    saveRequested_ = false;
}

void EditorWorkspace::syncRoot(const Project* project, const fs::path& experiment) {
    const auto root = project ? project->root : experiment.parent_path();
    if (browser_.root() != root)
        browser_.setRoot(root);
}

void EditorWorkspace::save(Report& report) {
    if (layout_.empty() || buildLayout_)
        return;
    std::error_code error;
    fs::create_directories(layout_.parent_path(), error);
    if (error) {
        report.logs.push(LogLevel::error, "Cannot save layout: " + error.message());
        return;
    }
    ImGui::SaveIniSettingsToDisk(pathText(layout_).c_str());
    ImGui::GetIO().WantSaveIniSettings = false;
}

void EditorWorkspace::dockspace() {
    const auto* window = ImGui::GetMainViewport();
    const auto root = workspaceId();
    if (buildLayout_) {
        buildLayout_ = false;
        ImGui::DockBuilderRemoveNode(root);
        ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(root, window->WorkSize);
        ImGuiID middle = root;
        const auto inspector = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.22f, nullptr, &middle);
        const auto bottom = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, 0.28f, nullptr, &middle);
        const auto outliner = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.26f, nullptr, &middle);
        ImGui::DockBuilderDockWindow(panels[0], middle);
        ImGui::DockBuilderDockWindow(panels[1], outliner);
        ImGui::DockBuilderDockWindow(panels[2], inspector);
        ImGui::DockBuilderDockWindow(panels[3], bottom);
        ImGui::DockBuilderDockWindow(panels[4], bottom);
        ImGui::DockBuilderFinish(root);
        saveRequested_ = true;
    }
    ImGui::DockSpaceOverViewport(root, window);
}

void EditorWorkspace::menu(Experiment* experiment, const std::string& title, std::optional<EditorAction>& action) {
    if (!ImGui::BeginMainMenuBar())
        return;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, scene_.document != nullptr))
            scene_.edit([&](CommandBus&) { save_scene(*scene_.document, scene_.document->path); });
        if (ImGui::MenuItem("New Project..."))
            action = EditorAction{EditorActionKind::newProject};
        if (ImGui::MenuItem("Open Project..."))
            action = EditorAction{EditorActionKind::openProject};
        if (ImGui::MenuItem("Switch to Project Hub"))
            action = EditorAction{EditorActionKind::hub};
        ImGui::Separator();
        if (ImGui::MenuItem("Save Layout"))
            saveRequested_ = true;
        if (ImGui::MenuItem("Exit"))
            action = EditorAction{EditorActionKind::exit};
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        for (std::size_t i = 0; i < visible_.size(); ++i)
            ImGui::MenuItem(panels[i], nullptr, &visible_[i]);
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Default Layout")) {
            visible_.fill(true);
            buildLayout_ = true;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Render")) {
        if (ImGui::MenuItem("Reload Experiment", "F5"))
            action = EditorAction{EditorActionKind::reload};
        if (ImGui::MenuItem("Reset Simulation", "Ctrl+R", false, experiment != nullptr))
            experiment->resetSimulation();
        if (ImGui::MenuItem("Capture Screenshot", nullptr, false, experiment != nullptr))
            action = EditorAction{EditorActionKind::capture};
        ImGui::EndMenu();
    }
    ImGui::Separator();
    ImGui::TextDisabled("%s", title.c_str());
    ImGui::EndMainMenuBar();
}

void EditorWorkspace::draw(const Project* project, SandboxRuntime& runtime, Report& report,
    const TcpStatus* listener, bool mcp, std::uint64_t texture, float delta, std::optional<EditorAction>& action) {
    auto* experiment = runtime.active() ? &runtime.experiment() : nullptr;
    if (runtime.scene() != scene_.document) {
        scene_ = {};
        scene_.document = runtime.scene();
        viewportPanel_.resetSceneInput();
    }
    if (scene_.document && !scene_.document->scene.contains(scene_.selected))
        scene_.selected.clear();
    std::string title = project ? project->name : "Standalone";
    if (scene_.document) {
        title += " / " + scene_.document->name;
        if (scene_.document->commands.dirty_since_save())
            title += " *";
    }
    menu(experiment, title, action);
    if (!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        if (ImGui::IsKeyPressed(ImGuiKey_F5, false))
            action = EditorAction{EditorActionKind::reload};
        if (experiment && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false))
            experiment->resetSimulation();
    }
    const bool selectContent = buildLayout_;
    dockspace();
    viewportPanel_.draw(experiment, texture, delta, visible_[0], viewport, action, scene_);
    inspector_.outliner(title, experiment, scene_, runtime.path(), browser_, visible_[1], action);
    inspector_.draw(experiment, browser_, scene_, visible_[2]);
    if (selectContent)
        ImGui::SetNextWindowFocus();
    browser_.draw(title, visible_[3], action);
    console_.draw(report, experiment ? experiment->profiler.last() : GpuFrameTime{}, listener, mcp, visible_[4]);
    if (saveRequested_ || ImGui::GetIO().WantSaveIniSettings) {
        saveRequested_ = false;
        save(report);
    }
}
}
