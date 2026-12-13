#include "editor/EditorIcons.hpp"
#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "scene/ViewportMath.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <ImGuizmo.h>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
void ViewportPanel::resetSceneInput() {
    clearGesture();
    hadGizmoPreview_ = false;
    gizmoEntity_.clear();
    ImGuizmo::Enable(false);
}

void ViewportPanel::sceneToolbar(SceneEditor& editor, bool compact) {
    constexpr const char* labels[]{"Select (Q)", "Translate (W)", "Rotate (E)", "Scale (R)"};
    constexpr Icon icons[]{Icon::select,Icon::move,Icon::rotate,Icon::scale};
    for (int mode=0;mode<4;++mode) {
        if (mode) ImGui::SameLine();
        if (iconButton(icons[mode],labels[mode],editor.operation==mode)) editor.operation=mode;
    }
    if (!compact) ImGui::SameLine();
    if (iconButton(local_ ? Icon::local : Icon::world,local_ ? "Local space" : "World space",local_))
        local_ = !local_;
    if (!compact) ImGui::SameLine();
    if (iconButton(Icon::snap,"Snap transforms",snap_)) snap_ = !snap_;
    if (!compact) ImGui::SameLine();
    auto& bus = editor.document->commands;
    ImGui::BeginDisabled(!bus.can_undo());
    if (iconButton(Icon::undo,"Undo (Ctrl+Z)"))
        editor.edit([](CommandBus& commands) { commands.undo(); });
    ImGui::EndDisabled();
    if (bus.can_undo())
        ImGui::SetItemTooltip("Undo %s (Ctrl+Z)", bus.undoLabel().data());
    if (!compact)
        ImGui::SameLine();
    ImGui::BeginDisabled(!bus.can_redo());
    if (iconButton(Icon::redo,"Redo (Ctrl+Y)"))
        editor.edit([](CommandBus& commands) { commands.redo(); });
    ImGui::EndDisabled();
    if (bus.can_redo())
        ImGui::SetItemTooltip("Redo %s (Ctrl+Y)", bus.redoLabel().data());
}

void SceneEditor::sceneShortcuts() {
    const auto& io = ImGui::GetIO();
    if (blocked || !ImGui::IsWindowFocused() || io.WantTextInput || ImGui::IsAnyItemActive() ||
        io.AppFocusLost || ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
        ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
        return;
    if (!temporary && ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S))
        edit([&](CommandBus&) { save_scene(*document, document->path); });
    const bool redo = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y);
    const bool alternateRedo = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
    if (redo || alternateRedo)
        edit([](CommandBus& commands) { commands.redo(); });
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z))
        edit([](CommandBus& commands) { commands.undo(); });
    constexpr ImGuiKey keys[] = {ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R};
    for (int mode = 0; mode < 4; ++mode)
        if (ImGui::Shortcut(keys[mode]))
            operation = mode;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_D) && document->scene.contains(selected))
        edit([&](CommandBus& bus) { select(bus.execute(duplicateSubtree(document->scene, selected)).front()); });
    if (ImGui::Shortcut(ImGuiKey_Delete) && document->scene.contains(selected))
        edit([&](CommandBus& commands) { commands.execute(DeleteEntity{selected}); });
}

bool ViewportPanel::gizmo(SceneEditor& editor, Experiment& experiment, ImGuiViewportRect rect, bool canStart) {
    auto& doc = *editor.document;
    const auto source = PreviewSource::gizmo;
    if (!editor.operation || !doc.scene.contains(editor.selected)) {
        doc.commands.cancelPreview(source);
        ImGuizmo::Enable(false);
        hadGizmoPreview_ = false;
        gizmoEntity_.clear();
        return false;
    }
    if (gizmoEntity_ != editor.selected || (hadGizmoPreview_ && !doc.commands.previewing(source)))
        ImGuizmo::Enable(false);
    gizmoEntity_ = editor.selected;
    ImGuizmo::Enable(canStart || ImGuizmo::IsUsingAny() || !ImGui::IsMouseClicked(ImGuiMouseButton_Left));
    doc.scene.update_world_transforms();
    const auto entity = doc.scene.entity(editor.selected);
    auto matrix = doc.scene.world(editor.selected).world_matrix;
    const auto extent = experiment.draw.extent;
    const auto half = glm::vec2{extent.width, extent.height} / (2.f * experiment.view2D.zoom);
    const auto pos = experiment.view2D.pos;
    const auto view = editor.view2D ? glm::translate(glm::mat4{1}, glm::vec3{-pos, -100.f}) : experiment.camera.view();
    const auto projection = editor.view2D ? glm::orthoRH_NO(-half.x, half.x, -half.y, half.y, -10000.f, 10000.f)
        : experiment.camera.guizmo_proj(float(extent.width) / extent.height);
    // ImGuizmo expects the Vulkan Y flip and reversed depth to be absent.
    // Skip its behind-camera early return, which leaves a draw-list clip rect pushed.
    if (!editor.view2D && !ImGuizmo::IsUsingAny() && (projection * view * matrix[3]).z < 0.001f)
        return false;
    auto operation = editor.operation == 1 ? ImGuizmo::TRANSLATE :
        editor.operation == 2 ? ImGuizmo::ROTATE : local_ ? ImGuizmo::SCALE : ImGuizmo::SCALEU;
    if (editor.view2D)
        operation = editor.operation == 1 ? ImGuizmo::TRANSLATE_X | ImGuizmo::TRANSLATE_Y :
            editor.operation == 2 ? ImGuizmo::ROTATE_Z : ImGuizmo::SCALE_X | ImGuizmo::SCALE_Y;
    const glm::vec3 snap{increments_[editor.operation - 1]};
    ImGuizmo::SetDrawlist();
    ImGuizmo::SetRect(rect.x, rect.y, rect.width, rect.height);
    ImGuizmo::SetOrthographic(editor.view2D);
    ImGuizmo::PushID(entity.identity.id.c_str());
    const auto changed = ImGuizmo::Manipulate(glm::value_ptr(view), glm::value_ptr(projection), operation,
        local_ ? ImGuizmo::LOCAL : ImGuizmo::WORLD, glm::value_ptr(matrix), nullptr,
        snap_ ? glm::value_ptr(snap) : nullptr);
    const bool usingGizmo = ImGuizmo::IsUsing();
    const bool overGizmo = ImGuizmo::IsOver();
    ImGuizmo::PopID();

    if (changed) {
        const auto local = parentLocal(doc.scene, entity.parent, matrix);
        auto transform = entity.transform;
        if (editor.operation == 1) {
            transform.position = glm::vec3(local[3]);
        } else if (const auto decomposed = decomposeTransform(local, false)) {
            if (editor.operation == 2)
                transform.rotation_deg = decomposed->rotation_deg;
            else
                transform.scale = decomposed->scale;
        }
        editor.edit([&](CommandBus& bus) { bus.preview(source, entity.identity.id, transform); });
    }
    if (!usingGizmo && doc.commands.previewing(source))
        editor.edit([&](CommandBus& bus) { bus.finishPreview(source); });
    hadGizmoPreview_ = doc.commands.previewing(source);
    return usingGizmo || (overGizmo && gesture_ == Gesture::none);
}
}

void vsb::SceneEditor::historyShortcuts() {
    const auto& io = ImGui::GetIO();
    if (!ImGui::IsWindowFocused() || io.WantTextInput || io.AppFocusLost || ImGui::IsAnyItemActive() ||
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
        ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
        return;
    const bool redo = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y);
    const bool alternate = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
    if (redo || alternate)
        edit([](CommandBus& bus) { bus.redo(); });
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z))
        edit([](CommandBus& bus) { bus.undo(); });
}
