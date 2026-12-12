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
ImGuiID workspaceId() {
    return ImHashStr("virtualSandbox workspace");
}

bool compactLayout() {
    const auto area = ImGui::GetMainViewport()->WorkSize;
    return area.x < editorTheme::units(760) || area.y < editorTheme::units(600);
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
        if (!buildLayout_) {
            const auto* tray = ImGui::FindWindowSettingsByID(ImHashStr("Assets"));
            if (!tray || !tray->DockId) tray = ImGui::FindWindowSettingsByID(ImHashStr("Content Browser"));
            if (tray && tray->DockId) {
                const auto dock = tray->DockId;
                for (int i=Assets; i<PanelCount; ++i)
                    if (!ImGui::FindWindowSettingsByID(ImHashStr(panels[i])))
                        ImGui::DockBuilderDockWindow(panels[i],dock);
            }
        }
    }
    syncRoot(project, experiment);
    visible_.fill(true);
    trayCollapsed_ = false;
    trayTab_ = Assets;
    if (!buildLayout_) {
        std::ifstream settings(traySettings(layout_));
        int collapsed, panel;
        if (settings >> collapsed >> panel) {
            trayCollapsed_ = collapsed == 1;
            int version = 0;
            settings >> version;
            trayTab_ = version == 2 && panel >= Assets && panel < PanelCount ? panel : panel == 4 ? Console : Assets;
        }
    }
    selectTray_ = !trayCollapsed_;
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
    if (!(settings << trayCollapsed_ << ' ' << trayTab_ << " 2\n"))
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
        // Absorb the status row in the tray to preserve the default render extent.
        const float trayHeight = .24f*window->Size.y-ImGui::GetFrameHeight();
        const float tray = trayHeight/std::max(1.f,window->WorkSize.y-ImGui::GetStyle().DockingSeparatorSize);
        const auto bottom = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Down, std::max(.18f,tray), nullptr, &middle);
        const float w = std::max(1.f,window->WorkSize.x);
        const float right = std::min(editorTheme::units(348),w*.34f);
        const float left = std::min(editorTheme::units(212),w*.185f);
        const auto inspector = ImGui::DockBuilderSplitNode(middle,ImGuiDir_Right,right/w,nullptr,&middle);
        const auto outliner = ImGui::DockBuilderSplitNode(middle,ImGuiDir_Left,left/(w-right),nullptr,&middle);
        ImGui::DockBuilderDockWindow(panels[Viewport],middle);
        ImGui::DockBuilderDockWindow(panels[Outliner],outliner);
        ImGui::DockBuilderDockWindow(panels[Inspector],inspector);
        for (int i=Assets; i<PanelCount; ++i) ImGui::DockBuilderDockWindow(panels[i],bottom);
        ImGui::DockBuilderFinish(root);
        saveRequested_ = true;
    }
    if (selectTray_)
        selectDockTab(panels[trayTab_]);
    editorTheme::Typeface strong(editorTheme::Font::strong);
    // Suppress the group close button even when Assets shares the dock with closable tabs.
    ImGui::DockSpaceOverViewport(root, window, ImGuiDockNodeFlags_NoCloseButton);
}

void EditorWorkspace::showTray(int panel) {
    trayCollapsed_ = false;
    trayTab_ = panel;
    visible_[panel] = true;
    selectTray_ = true;
    saveRequested_ = true;
}

void EditorWorkspace::draw(const Project* project, SandboxRuntime& runtime, Report& report,
    const TcpStatus* listener, bool mcp, std::uint64_t texture, ThumbnailSource& previews, float delta, std::optional<EditorAction>& action) {
    auto* experiment = runtime.active() ? &runtime.experiment() : nullptr;
    if (runtime.scene() != scene_.document) {
        scene_ = {};
        scene_.document = runtime.scene();
        if (project) scene_.projectRoot = project->root;
        inspector_ = {};
        if (experiment) {
            bool graphics = false;
            for (const auto& pass : experiment->graph().passes) {
                scene_.view2D |= pass.type == "render_2d";
                graphics |= pass.type == "graphics";
            }
            scene_.view2D &= !graphics;
        }
        viewportPanel_.resetSceneInput();
    }
    scene_.runtime = &runtime;
    if (!scene_.document && (!scene_.standalone || scene_.generation != runtime.generation())) {
        scene_.standalone = std::make_shared<SceneDocument>();
        scene_.generation = runtime.generation();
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
    if (!hadIssue_ && issue) showTray(ShaderErrors);
    hadIssue_ = issue != nullptr;
    browser_.poll();
    scene_.previews = &previews;
    scene_.assets = browser_.listing();
    scene_.assetRoot = browser_.root();
    menu(report,experiment, title, issue, listener, mcp, action);
    if (!ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() && !ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        if (!scene_.temporary && ImGui::Shortcut(ImGuiKey_F5, ImGuiInputFlags_RouteGlobal))
            action = EditorAction{EditorActionKind::reload};
        if (experiment && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_R, ImGuiInputFlags_RouteGlobal))
            experiment->resetSimulation();
    }
    dockspace();
    viewportPanel_.draw(experiment, texture, delta, visible_[Viewport], viewport, action, scene_);
    inspector_.outliner(title, experiment, scene_, runtime.path(), browser_, visible_[Outliner], action);
    inspector_.draw(experiment, browser_, scene_, visible_[Inspector]);
    if (!trayCollapsed_) {
        browser_.draw(project!=nullptr, scene_, experiment, visible_[Assets], action);
        console_.draw(report, experiment, viewport.status, listener, mcp, visible_,
                      issue ? &issue->diagnostic : nullptr);
        const auto* window = ImGui::FindWindowByName(panels[trayTab_]);
        if (selectTray_ && window && (!window->DockId || window->DockTabIsVisible))
            selectTray_ = false;
        if (!selectTray_) {
            for (int i = Assets; i < PanelCount; ++i) {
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
