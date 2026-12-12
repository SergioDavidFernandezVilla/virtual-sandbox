#include "editor/EditorWorkspace.hpp"
#include "editor/EditorTheme.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include "core/PathText.hpp"
#include <imgui_internal.h>
#include "editor/EditorIcons.hpp"
#include "core/Report.hpp"
#include <format>

namespace vsb {
void EditorWorkspace::menu(const Report& report, Experiment* experiment, const std::string& title, const RuntimeIssue* issue,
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
        const auto& bus = scene_.history();
        const auto undo = bus.can_undo() ? "Undo " + std::string(bus.undoLabel()) : "Undo";
        const auto redo = bus.can_redo() ? "Redo " + std::string(bus.redoLabel()) : "Redo";
        if (ImGui::MenuItem(undo.c_str(), "Ctrl+Z", false, bus.can_undo()))
            scene_.edit([](CommandBus& commands) { commands.undo(); });
        if (ImGui::MenuItem(redo.c_str(), "Ctrl+Y", false, bus.can_redo()))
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
    const auto bar = [](ImGuiDir dir, const char* id) {
        constexpr auto flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoScrollbar;
        return ImGui::BeginViewportSideBar(id, ImGui::GetMainViewport(), dir, ImGui::GetFrameHeight(), flags)
            && ImGui::BeginMenuBar();
    };
    const float width = ImGui::GetWindowWidth();
    const float start = width * .5f - 2 * (ImGui::GetFrameHeight()+editorTheme::units(3))
                        - 1.5f * ImGui::GetStyle().ItemSpacing.x;
    const bool separate = ImGui::GetCursorPosX() > start;
    if (separate) ImGui::EndMainMenuBar();
    if (!separate || bar(ImGuiDir_Up, "##Transport")) {
        ImGui::SetCursorPosX(start);
        const auto mode = viewport.mode;
        const bool edit = mode == Playback::edit, paused = mode == Playback::paused;
        const auto& history = scene_.history();
        const bool busy = viewport.jobBusy || history.previewing(PreviewSource::inspector) ||
                          history.previewing(PreviewSource::gizmo);
        const auto control = [&](Icon icon, const char* hint, Transport request, bool enabled) {
            ImGui::BeginDisabled(!experiment || !enabled);
            if (iconButton(icon,hint)) viewport.request = request;
            ImGui::EndDisabled();
        };
        control(Icon::play, paused ? "Resume" : "Play", paused ? Transport::resume : Transport::start,
                paused || (edit && !busy));
        control(Icon::pause, "Pause", Transport::pause, !edit && !paused);
        control(Icon::step, "Step +1", Transport::step, paused);
        control(Icon::stop, "Stop", Transport::stop, !edit);
        if (!edit)
            ImGui::TextColored(editorTheme::connected, "%s", paused ? "Paused (temporary)" : "Play (temporary)");
        if (ImGui::GetContentRegionAvail().x > editorTheme::units(100)) {
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), width-ImGui::CalcTextSize(title.c_str()).x-16));
            ImGui::TextDisabled("%s", title.c_str());
            ImGui::SetItemTooltip("%s", title.c_str());
        }
        if (separate) ImGui::EndMenuBar();
        else ImGui::EndMainMenuBar();
    }
    if (separate) ImGui::End();

    if (bar(ImGuiDir_Down,"##EditorStatus")) {
        const auto& status = viewport.status;
        auto label = mcpStatusText(listener,mcp);
        if (status.job) label = std::format("MCP  {}/{}",status.job->completed,status.job->total);
        const float right = width-ImGui::CalcTextSize(label.c_str()).x-editorTheme::units(24);
        float edge = right;
        if (experiment && width > editorTheme::units(680)) {
            editorTheme::Typeface mono(editorTheme::Font::mono);
            const auto extent = experiment->draw.extent;
            auto metrics = std::format("{}x{}   {:.0f} FPS",extent.width,extent.height,ImGui::GetIO().Framerate);
            if (width > editorTheme::units(940)) {
                const auto mib = [](auto bytes) { return std::to_string(bytes >> 20)+" MiB"; };
                metrics += std::format("    VRAM {}   RSS {}",
                    status.memory.available ? mib(status.memory.used) : "-",
                    status.rss ? mib(*status.rss) : "-");
            }
            edge -= ImGui::CalcTextSize(metrics.c_str()).x+editorTheme::units(20);
            ImGui::SetCursorPosX(edge);
            ImGui::TextDisabled("%s",metrics.c_str());
        }
        ImGui::SetCursorPosX(right);
        if (editorTheme::statusButton((label+"###mcp-status").c_str(),mcpStatusColor(listener,mcp))) showTray(Mcp);
        ImGui::SetCursorPosX(editorTheme::units(8));
        if (issue) {
            if (editorTheme::statusButton(issue->reload ? "Reload failed" : "Load failed",editorTheme::error))
                showTray(ShaderErrors);
            ImGui::SetItemTooltip("%s",pathText(issue->path).c_str());
            if (ImGui::SmallButton("Retry"))
                action = EditorAction{issue->reload ? EditorActionKind::reload : EditorActionKind::loadExperiment,issue->path};
        } else {
            const auto message = report.logs.latest();
            const auto p = ImGui::GetWindowPos();
            ImGui::PushClipRect(p,{p.x+edge-10,p.y+ImGui::GetWindowHeight()},true);
            ImGui::TextDisabled("%s",ImGui::GetTime()<recoveredUntil_ ? "Render ready" :
                message.empty() ? "Ready" : message.c_str());
            ImGui::PopClipRect();
        }
        ImGui::EndMenuBar();
    }
    ImGui::End();
}
}
