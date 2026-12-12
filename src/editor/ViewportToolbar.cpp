#include "editor/EditorIcons.hpp"
#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/Experiment.hpp"
#include "editor/EditorTheme.hpp"

namespace vsb {
bool ViewportPanel::toolbar(Experiment& experiment, SceneEditor& editor, ViewportState& state,
                            std::optional<EditorAction>& action, float delta) {
    const bool edit = state.mode == Playback::edit;

    const float width = ImGui::GetContentRegionAvail().x;
    const float unit = ImGui::GetFontSize();
    const float tool = ImGui::GetFrameHeight()+unit*.2f+ImGui::GetStyle().ItemSpacing.x;
    const bool inlineView = width >= 16*unit;
    const bool wide = editor.document && width >= 16*unit+8*tool;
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
    if (width > 6*unit) {
        if (ImGui::Button(editor.view2D ? "2D" : "3D")) editor.view2D = !editor.view2D;
        ImGui::SetItemTooltip("Switch between 2D and 3D navigation");
        ImGui::SameLine();
    }
    if (inlineView) {
        view();
        ImGui::SameLine();
    }
    const bool inlineOverlays = !editor.view2D && width >= 24*unit+(wide ? 8*tool : 0);
    if (inlineOverlays) {
        const auto toggle = [](const char* label, bool& value, const char* hint) {
            ImGui::PushStyleColor(ImGuiCol_Button,value ? editorTheme::selection : editorTheme::elevated);
            if (ImGui::Button(label)) value = !value;
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s",hint);
            ImGui::SameLine();
        };
        toggle("Grid",overlays_.grid,"XZ reference grid");
        toggle("HUD",overlays_.hud,"Performance overlay");
    }
    bool retry = false;
    if (ImGui::Button(state.resizeFailed ? "Retry..." : "..."))
        ImGui::OpenPopup("Viewport controls");
    if (ImGui::BeginPopup("Viewport controls")) {
        if (width <= 6*unit) ImGui::Checkbox("2D", &editor.view2D);
        if (!inlineView) view();
        if (!editor.view2D && !inlineOverlays) {
            ImGui::Checkbox("XZ grid", &overlays_.grid);
            ImGui::Checkbox("Performance HUD", &overlays_.hud);
        }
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
        {
            editorTheme::Typeface mono(editorTheme::Font::mono);
            ImGui::TextDisabled("%ux%u | %.0f FPS | %.2f ms GPU", extent.width, extent.height,
                            delta > 0 ? 1.f / delta : 0.f, experiment.profiler.last().total);
        }
        ImGui::EndPopup();
    }
    if (wide) {
        ImGui::SameLine(ImGui::GetCursorPosX()+width-8*tool);
        sceneToolbar(editor,false);
    }
    if (!edit) {
        const auto pos = ImGui::GetWindowPos();
        const float y = ImGui::GetCursorScreenPos().y - 2;
        ImGui::GetWindowDrawList()->AddLine({pos.x,y}, {pos.x+ImGui::GetWindowWidth(),y},
            ImGui::GetColorU32(state.mode==Playback::paused ? editorTheme::warning : editorTheme::connected), 2.f);
    }
    return retry;
}
}
