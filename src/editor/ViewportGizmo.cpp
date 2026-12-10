#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>

namespace vsb {
void ViewportPanel::resetSceneInput() {
    std::ranges::fill(dragging_, false);
    picking_ = false;
    orbiting_ = false;
    hadGizmoPreview_ = false;
    gizmoEntity_.clear();
    ImGuizmo::Enable(false);
}

void ViewportPanel::sceneToolbar(SceneEditor& editor) {
    constexpr const char* labels[] = {"Select (Q)", "Move (W)", "Rotate (E)", "Scale (R)"};
    ImGui::SetNextItemWidth(115);
    if (ImGui::BeginCombo("##gizmo-operation", labels[gizmoMode_])) {
        for (int mode = 0; mode < 4; ++mode)
            if (ImGui::Selectable(labels[mode], mode == gizmoMode_))
                gizmoMode_ = mode;
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(local_ ? "Local" : "World"))
        local_ = !local_;
    ImGui::SetItemTooltip("Toggle transform space");
    ImGui::SameLine();
    auto& bus = editor.document->commands;
    ImGui::BeginDisabled(!bus.can_undo());
    if (ImGui::Button("Undo"))
        editor.edit([](CommandBus& commands) { commands.undo(); });
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!bus.can_redo());
    if (ImGui::Button("Redo"))
        editor.edit([](CommandBus& commands) { commands.redo(); });
    ImGui::EndDisabled();
}

void ViewportPanel::sceneShortcuts(SceneEditor& editor) {
    const auto& io = ImGui::GetIO();
    if (!ImGui::IsWindowFocused() || io.WantTextInput || ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
    if (io.KeyCtrl) {
        if (pressed(ImGuiKey_S))
            editor.edit([&](CommandBus&) { save_scene(*editor.document, editor.document->path); });
        else if (pressed(ImGuiKey_Y) || (io.KeyShift && pressed(ImGuiKey_Z)))
            editor.edit([](CommandBus& commands) { commands.redo(); });
        else if (pressed(ImGuiKey_Z))
            editor.edit([](CommandBus& commands) { commands.undo(); });
    } else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        constexpr ImGuiKey keys[] = {ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R};
        for (int mode = 0; mode < 4; ++mode)
            if (pressed(keys[mode]))
                gizmoMode_ = mode;
        if (pressed(ImGuiKey_Delete) && editor.document->scene.contains(editor.selected))
            editor.edit([&](CommandBus& commands) { commands.execute(DeleteEntity{editor.selected}); });
    }
}

bool ViewportPanel::gizmo(SceneEditor& editor, Experiment& experiment, ImGuiViewportRect rect) {
    auto& doc = *editor.document;
    const auto source = PreviewSource::gizmo;
    if (!gizmoMode_ || !doc.scene.contains(editor.selected)) {
        doc.commands.cancelPreview(source);
        ImGuizmo::Enable(false);
        hadGizmoPreview_ = false;
        gizmoEntity_.clear();
        return false;
    }
    if (gizmoEntity_ != editor.selected || (hadGizmoPreview_ && !doc.commands.previewing(source)))
        ImGuizmo::Enable(false);
    gizmoEntity_ = editor.selected;
    ImGuizmo::Enable(true);
    doc.scene.update_world_transforms();
    const auto entity = doc.scene.entity(editor.selected);
    auto matrix = doc.scene.world(editor.selected).world_matrix;
    const auto view = experiment.camera.view();
    const auto projection = experiment.camera.guizmo_proj(rect.width / rect.height);
    // ImGuizmo expects the Vulkan Y flip and reversed depth to be absent.
    // Skip its behind-camera early return, which leaves a draw-list clip rect pushed.
    if (!ImGuizmo::IsUsingAny() && (projection * view * matrix[3]).z < 0.001f)
        return false;
    const auto operation = gizmoMode_ == 1 ? ImGuizmo::TRANSLATE :
        gizmoMode_ == 2 ? ImGuizmo::ROTATE : local_ ? ImGuizmo::SCALE : ImGuizmo::SCALEU;
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(rect.x, rect.y, rect.width, rect.height);
    ImGuizmo::SetOrthographic(false);
    ImGuizmo::PushID(entity.identity.id.c_str());
    const auto changed = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation,
        local_ ? ImGuizmo::LOCAL : ImGuizmo::WORLD, glm::value_ptr(matrix));
    const bool usingGizmo = ImGuizmo::IsUsing();
    const bool overGizmo = ImGuizmo::IsOver();
    ImGuizmo::PopID();

    if (changed) {
        const auto inverse = entity.parent.empty() ? glm::mat4{1} : doc.scene.world(entity.parent).inv_world_matrix;
        const auto local = inverse * matrix;
        auto transform = entity.transform;
        if (gizmoMode_ == 1) {
            transform.position = glm::vec3(local[3]);
        } else if (const auto decomposed = decomposeTransform(local, false)) {
            if (gizmoMode_ == 2)
                transform.rotation_deg = decomposed->rotation_deg;
            else
                transform.scale = decomposed->scale;
        }
        editor.edit([&](CommandBus& bus) { bus.preview(source, entity.identity.id, transform); });
    }
    if (!usingGizmo && doc.commands.previewing(source))
        editor.edit([&](CommandBus& bus) { bus.finishPreview(source); });
    hadGizmoPreview_ = doc.commands.previewing(source);
    return overGizmo || usingGizmo;
}
}
