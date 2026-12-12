#include "editor/EditorIcons.hpp"
#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>

namespace vsb {
bool ViewportPanel::toolbar(Experiment& experiment, SceneEditor& editor, ViewportState& state,
                            std::optional<EditorAction>& action, float delta) {
    const bool edit = state.mode == Playback::edit;
    const bool paused = state.mode == Playback::paused;
    const float width = ImGui::GetContentRegionAvail().x;
    const float unit = ImGui::GetFontSize();
    const auto buttonWidth = [](const char* text) {
        return ImGui::CalcTextSize(text).x + 2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x;
    };
    const float tool = ImGui::GetFrameHeight()+unit*.2f+ImGui::GetStyle().ItemSpacing.x;
    const float primary = buttonWidth("3D")+buttonWidth(state.resizeFailed ? "Retry..." : "...")+
                          (edit ? tool : 3*tool);
    const float indicator = edit ? 0.f : ImGui::CalcTextSize("Paused (temporary)").x;
    const bool narrow = width < primary;
    const float selector = state.target.choices.size() > 1 ? 11 * unit : 0;
    const bool inlineView = width >= primary + indicator + selector;
    const auto view = [&] {
        const auto label = "View: " + state.target.name;
        ImGui::SetNextItemWidth(10 * unit);
        if (ImGui::BeginCombo("##target", label.c_str())) {
            for (const auto& name : state.target.choices)
                if (ImGui::Selectable(name.c_str(), name == state.target.name))
                    state.target.name = name;
            ImGui::EndCombo();
        }
    };
    const bool wide = editor.document && width >= primary + indicator + selector + 8*tool;
    const auto transport = [&] {
        const auto* doc = editor.document;
        const bool busy = state.jobBusy || (doc && (doc->commands.previewing(PreviewSource::inspector) ||
                                                  doc->commands.previewing(PreviewSource::gizmo)));
        ImGui::BeginDisabled(edit && busy);
        if (iconButton(edit || paused ? Icon::play : Icon::pause,edit ? "Play" : paused ? "Resume" : "Pause"))
            state.request = edit ? Transport::start : paused ? Transport::resume : Transport::pause;
        ImGui::EndDisabled();
        if (busy && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("Wait for the render job or edit gesture to finish");
        if (!edit) {
            ImGui::SameLine();
            ImGui::BeginDisabled(!paused);
            if (iconButton(Icon::step,"Step +1"))
                state.request = Transport::step;
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (iconButton(Icon::stop,"Stop"))
                state.request = Transport::stop;
        }
        ImGui::SameLine();
        if (ImGui::Button(editor.view2D ? "2D" : "3D"))
            editor.view2D = !editor.view2D;
        ImGui::SetItemTooltip("Switch between 2D and 3D navigation");
    };
    if (!narrow) {
        transport();
        ImGui::SameLine();
    }
    if (inlineView && selector) {
        view();
        ImGui::SameLine();
    }
    if (wide) {
        sceneToolbar(editor, false);
        ImGui::SameLine();
        if (iconButton(Icon::snap,"Snap transforms",snap_)) snap_ = !snap_;
        ImGui::SameLine();
    }
    bool retry = false;
    if (ImGui::Button(state.resizeFailed ? "Retry..." : narrow && !edit ? "Play..." : "..."))
        ImGui::OpenPopup("Viewport controls");
    if (ImGui::BeginPopup("Viewport controls")) {
        if (narrow)
            transport();
        if (!inlineView && selector)
            view();
        if (editor.document) {
            if (!wide)
                sceneToolbar(editor, false);
            ImGui::Checkbox("Snap transforms", &snap_);
            constexpr const char* labels[]{"Position", "Degrees", "Scale"};
            for (int i = 0; i < 3; ++i) {
                ImGui::SetNextItemWidth(7 * unit);
                ImGui::DragFloat(labels[i], &increments_[i], .01f, .001f, 10000.f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
            }
        }
        ImGui::Separator();
        if (!editor.view2D && ImGui::MenuItem("Free camera", "C", experiment.camera.mode() == CameraMode::free))
            experiment.camera.setMode(experiment.camera.mode() == CameraMode::free ? CameraMode::orbit : CameraMode::free);
        if (ImGui::MenuItem("Reset Camera")) {
            if (editor.view2D)
                experiment.view2D = editor.document ? editor.document->camera2D : Camera2D{};
            else
                experiment.camera.reset();
        }
        if (ImGui::MenuItem("Reset Simulation"))
            experiment.resetSimulation();
        if (ImGui::MenuItem("Reload", "F5", false, edit))
            action = EditorAction{EditorActionKind::reload};
        if (ImGui::MenuItem("Capture PNG"))
            action = EditorAction{EditorActionKind::capture};
        if (state.resizeFailed)
            retry = ImGui::MenuItem("Retry resize", nullptr, false, edit);
        const auto extent = experiment.draw.extent;
        ImGui::TextDisabled("%ux%u | %.0f FPS | %.2f ms GPU", extent.width, extent.height,
                            delta > 0 ? 1.f / delta : 0.f, experiment.profiler.last().total);
        ImGui::EndPopup();
    }
    if (!edit && width >= primary + indicator + (inlineView ? selector : 0)) {
        ImGui::SameLine();
        ImGui::TextColored(ImGui::GetStyleColorVec4(ImGuiCol_CheckMark), "%s", paused ? "Paused (temporary)" : "Play (temporary)");
    }
    if (!edit) {
        const auto pos = ImGui::GetWindowPos();
        const float y = ImGui::GetCursorScreenPos().y - 2;
        ImGui::GetWindowDrawList()->AddLine({pos.x,y}, {pos.x+ImGui::GetWindowWidth(),y},
            ImGui::GetColorU32(ImGuiCol_CheckMark), 2.f);
    }
    return retry;
}
}
