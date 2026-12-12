#include "editor/EditorWorkspace.hpp"
#include "editor/EditorTheme.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include "core/PathText.hpp"
#include <imgui_internal.h>

namespace vsb {
void EditorWorkspace::menu(Experiment* experiment, const std::string& title, const RuntimeIssue* issue,
                           const TcpStatus* listener, bool mcp, std::optional<EditorAction>& action) {
    if (!ImGui::BeginMainMenuBar())
        return;
    if (ImGui::BeginMenu("File")) {
        ImGui::BeginDisabled(scene_.temporary);
        if (ImGui::MenuItem("New Scene...", nullptr, false, !browser_.root().empty())) {
            showTray(Assets);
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
        ImGui::EndDisabled();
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
            if (ImGui::MenuItem(panels[i], nullptr, visible_[i] && (i < Assets || !trayCollapsed_))) {
                if (i >= Assets && trayCollapsed_)
                    showTray(static_cast<int>(i));
                else
                    visible_[i] = !visible_[i];
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Show Diagnostics")) {
            showTray(issue ? ShaderErrors : Console);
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
        if (ImGui::MenuItem("Reset Layout")) {
            ImGui::ClearIniSettings();
            visible_.fill(true);
            buildLayout_ = true;
            trayTab_ = Assets;
        }
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Render")) {
        if (ImGui::MenuItem("Reload Experiment", "F5", false, !scene_.temporary))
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

    if (!issue && ImGui::GetTime() < recoveredUntil_)
        statusWidth += buttonWidth("Render ready");
    const auto status = [&] {
        if (issue) {
            if (editorTheme::statusButton(issueLabel, editorTheme::error)) {
                showTray(ShaderErrors);
            }
            ImGui::SetItemTooltip("%s", pathText(issue->path).c_str());
            if (ImGui::SmallButton("Retry"))
                action = EditorAction{issue->reload ? EditorActionKind::reload : EditorActionKind::loadExperiment, issue->path};
        }
        if (editorTheme::statusButton(mcpLabel.c_str(), mcpStatusColor(listener, mcp))) {
            showTray(Mcp);
        }
        if (!issue && ImGui::GetTime() < recoveredUntil_)
            ImGui::TextColored(editorTheme::connected, "Render ready");
    };

    const bool separateStatus = ImGui::GetContentRegionAvail().x < statusWidth + ImGui::GetStyle().ItemSpacing.x;
    ImGui::Separator();
    const float edge = ImGui::GetWindowWidth()-statusWidth-editorTheme::units(16);
    if (!separateStatus) ImGui::PushClipRect(ImGui::GetWindowPos(),{edge,ImGui::GetFrameHeight()},true);
    ImGui::TextDisabled("%s", title.c_str());
    ImGui::SetItemTooltip("%s",title.c_str());
    if (!separateStatus) {
        ImGui::PopClipRect();
        ImGui::SetCursorPosX(edge);
        status();
    }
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

}
