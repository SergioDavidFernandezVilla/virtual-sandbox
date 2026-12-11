#include "editor/EditorWorkspace.hpp"
#include "core/PathText.hpp"
#include "editor/ProjectManager.hpp"
#include "editor/EditorTheme.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <fstream>

namespace vsb {
namespace fs = std::filesystem;
namespace {
constexpr const char* panels[] = {"Viewport", "Outliner", "Inspector", "Content Browser", "Console & Profiler"};

ImGuiID workspaceId() {
    return ImHashStr("virtualSandbox workspace");
}

bool compactLayout() {
    const auto area = ImGui::GetMainViewport()->WorkSize;
    return area.x < editorTheme::units(950) || area.y < editorTheme::units(600);
}

fs::path traySettings(fs::path layout) {
    return layout.concat(".panels");
}

void selectDockTab(const char* name) {
    const auto id = ImHashStr(name);
    const auto* window = ImGui::FindWindowByName(name);
    const auto* settings = ImGui::FindWindowSettingsByID(id);
    const auto dockId = window && window->DockId ? window->DockId : settings ? settings->DockId : 0;
    if (auto* node = ImGui::DockBuilderGetNode(dockId)) {
        node->SelectedTabId = ImHashStr("#TAB", 0, id);
        if (node->TabBar)
            node->TabBar->NextSelectedTabId = node->SelectedTabId;
    }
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
    trayCollapsed_ = false;
    trayTab_ = 3;
    if (!buildLayout_) {
        std::ifstream settings(traySettings(layout_));
        int collapsed, panel;
        if (settings >> collapsed >> panel) {
            trayCollapsed_ = collapsed == 1;
            trayTab_ = panel == 4 ? 4 : 3;
        }
    }
    selectTray_ = !trayCollapsed_;
    requestedTab_ = ConsoleTab::none;
    hadIssue_ = false;
    recoveredUntil_ = 0;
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

void EditorWorkspace::suspendViewport(SceneDocument* document) {
    viewport.resize.reset();
    if (document)
        document->commands.cancelPreview(PreviewSource::gizmo);
    viewportPanel_.resetSceneInput();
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
    std::ofstream settings(traySettings(layout_));
    if (!(settings << trayCollapsed_ << ' ' << trayTab_ << '\n'))
        report.logs.push(LogLevel::error, "Cannot save bottom panel state: " + pathText(traySettings(layout_)));
    ImGui::GetIO().WantSaveIniSettings = false;
}

void EditorWorkspace::dockspace() {
    const auto* window = ImGui::GetMainViewport();
    const auto root = workspaceId();
    if (buildLayout_) {
        buildLayout_ = false;
        const bool compact = compactLayout();
        trayCollapsed_ = compact;
        selectTray_ = !compact;
        ImGui::DockBuilderRemoveNode(root);
        ImGui::DockBuilderAddNode(root, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(root, window->WorkSize);
        ImGuiID middle = root;
        const auto inspector = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, compact ? 0.30f : 0.22f, nullptr, &middle);
        const auto bottom = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, 0.20f, nullptr, &middle);
        const auto outliner = compact ? inspector : ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.23f, nullptr, &middle);
        ImGui::DockBuilderDockWindow(panels[0], middle);
        ImGui::DockBuilderDockWindow(panels[1], outliner);
        ImGui::DockBuilderDockWindow(panels[2], inspector);
        ImGui::DockBuilderDockWindow(panels[3], bottom);
        ImGui::DockBuilderDockWindow(panels[4], bottom);
        ImGui::DockBuilderFinish(root);
        saveRequested_ = true;
    }
    if (selectTray_ || requestedTab_ != ConsoleTab::none)
        selectDockTab(panels[trayTab_]);
    ImGui::DockSpaceOverViewport(root, window);
}

void EditorWorkspace::showTray(int panel) {
    trayCollapsed_ = false;
    trayTab_ = panel;
    visible_[panel] = true;
    selectTray_ = true;
    saveRequested_ = true;
}

void EditorWorkspace::menu(Experiment* experiment, const std::string& title, const RuntimeIssue* issue,
                           const TcpStatus* listener, bool mcp, std::optional<EditorAction>& action) {
    if (!ImGui::BeginMainMenuBar())
        return;
    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Scene...", nullptr, false, !browser_.root().empty())) {
            showTray(3);
            browser_.newScene();
        }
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
    if (ImGui::BeginMenu("Edit")) {
        const auto* bus = scene_.document ? &scene_.document->commands : nullptr;
        const auto undo = bus && bus->can_undo() ? "Undo " + std::string(bus->undoLabel()) : "Undo";
        const auto redo = bus && bus->can_redo() ? "Redo " + std::string(bus->redoLabel()) : "Redo";
        if (ImGui::MenuItem(undo.c_str(), "Ctrl+Z", false, bus && bus->can_undo()))
            scene_.edit([](CommandBus& commands) { commands.undo(); });
        if (ImGui::MenuItem(redo.c_str(), "Ctrl+Y", false, bus && bus->can_redo()))
            scene_.edit([](CommandBus& commands) { commands.redo(); });
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("View")) {
        for (std::size_t i = 0; i < visible_.size(); ++i) {
            if (ImGui::MenuItem(panels[i], nullptr, visible_[i] && (i < 3 || !trayCollapsed_))) {
                if (i >= 3 && trayCollapsed_)
                    showTray(static_cast<int>(i));
                else
                    visible_[i] = !visible_[i];
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Show Diagnostics")) {
            showTray(4);
            if (issue)
                requestedTab_ = ConsoleTab::shader;
        }
        if (ImGui::MenuItem(trayCollapsed_ ? "Expand Bottom Panel" : "Collapse Bottom Panel")) {
            if (trayCollapsed_)
                showTray(trayTab_);
            else {
                trayCollapsed_ = true;
                saveRequested_ = true;
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Default Layout")) {
            visible_.fill(true);
            buildLayout_ = true;
            trayTab_ = 3;
            requestedTab_ = ConsoleTab::none;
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
    const auto* issueLabel = issue && issue->reload ? "Reload failed" : "Load failed";
    const auto mcpLabel = mcpStatusText(listener, mcp) + "###mcp-status";
    const auto buttonWidth = [](const char* label) {
        return ImGui::CalcTextSize(label, nullptr, true).x + 2 * ImGui::GetStyle().FramePadding.x +
               ImGui::GetStyle().ItemSpacing.x;
    };
    float statusWidth = buttonWidth(mcpLabel.c_str());
    if (issue)
        statusWidth += buttonWidth(issueLabel) + buttonWidth("Retry");

    const auto status = [&] {
        if (issue) {
            if (editorTheme::statusButton(issueLabel, editorTheme::error)) {
                showTray(4);
                requestedTab_ = ConsoleTab::shader;
            }
            ImGui::SetItemTooltip("%s", pathText(issue->path).c_str());
            if (ImGui::SmallButton("Retry"))
                action = EditorAction{issue->reload ? EditorActionKind::reload : EditorActionKind::loadExperiment, issue->path};
        }
        if (editorTheme::statusButton(mcpLabel.c_str(), mcpStatusColor(listener, mcp))) {
            showTray(4);
            requestedTab_ = ConsoleTab::mcp;
        }
        if (!issue && ImGui::GetTime() < recoveredUntil_)
            ImGui::TextColored(editorTheme::connected, "Render ready");
    };

    const bool separateStatus = ImGui::GetContentRegionAvail().x < statusWidth + ImGui::GetStyle().ItemSpacing.x;
    ImGui::Separator();
    if (!separateStatus)
        status();
    ImGui::TextDisabled("%s", title.c_str());
    ImGui::EndMainMenuBar();
    if (!separateStatus)
        return;

    constexpr auto flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking |
                           ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar;
    if (ImGui::BeginViewportSideBar("##EditorStatus", ImGui::GetMainViewport(), ImGuiDir_Up, ImGui::GetFrameHeight(), flags) &&
        ImGui::BeginMenuBar()) {
        status();
        ImGui::EndMenuBar();
    }
    ImGui::End();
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
    const auto* issue = runtime.issue() ? &*runtime.issue() : nullptr;
    if (hadIssue_ && !issue)
        recoveredUntil_ = ImGui::GetTime() + 4.0;
    hadIssue_ = issue != nullptr;
    menu(experiment, title, issue, listener, mcp, action);
    if (!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        if (ImGui::Shortcut(ImGuiKey_F5, ImGuiInputFlags_RouteGlobal))
            action = EditorAction{EditorActionKind::reload};
        if (experiment && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_R, ImGuiInputFlags_RouteGlobal))
            experiment->resetSimulation();
    }
    dockspace();
    viewportPanel_.draw(experiment, texture, delta, visible_[0], viewport, action, scene_);
    inspector_.outliner(title, experiment, scene_, runtime.path(), browser_, visible_[1], action);
    inspector_.draw(experiment, browser_, scene_, visible_[2]);
    if (!trayCollapsed_) {
        browser_.draw(title, visible_[3], action);
        console_.draw(report, experiment ? experiment->profiler.last() : GpuFrameTime{}, listener, mcp, visible_[4],
                      issue ? &issue->diagnostic : nullptr, requestedTab_);
        const auto* window = ImGui::FindWindowByName(panels[trayTab_]);
        if (selectTray_ && window && (!window->DockId || window->DockTabIsVisible))
            selectTray_ = false;
        if (!selectTray_ && requestedTab_ == ConsoleTab::none) {
            for (int i = 3; i <= 4; ++i) {
                const auto* tab = ImGui::FindWindowByName(panels[i]);
                if (tab && visible_[i] && tab->DockTabIsVisible && tab->DockNode && tab->DockNode->IsFocused && trayTab_ != i) {
                    trayTab_ = i;
                    saveRequested_ = true;
                }
            }
        }
    }
    if (saveRequested_ || ImGui::GetIO().WantSaveIniSettings) {
        saveRequested_ = false;
        save(report);
    }
}
}
