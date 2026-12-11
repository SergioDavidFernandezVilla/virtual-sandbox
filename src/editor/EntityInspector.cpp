#include "editor/InspectorPanel.hpp"
#include "editor/SceneEditor.hpp"
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
namespace {
void field(const char* label) {
    const auto column = ImGui::GetFontSize() * 7.5f;
    const auto start = ImGui::GetCursorPosX();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    if (ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 19)
        ImGui::SameLine(start + column);
    ImGui::SetNextItemWidth(-FLT_MIN);
}

template<class Edit>
void previewItem(SceneEditor& editor, bool changed, const Edit& value) {
    const bool commit = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
    if (changed)
        editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, value); });
    if (commit)
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
}

void transformInspector(SceneEditor& editor, SceneEntity& entity) {
    auto& value = entity.transform;
    const auto drag = [&](const char* label, glm::vec3& vector, float speed) {
        const bool inlineAxes = ImGui::GetContentRegionAvail().x >= ImGui::GetFontSize() * 30;
        ImGui::PushID(label);
        field(label);
        const auto spacing = ImGui::GetStyle().ItemInnerSpacing.x;
        const auto width = (ImGui::GetContentRegionAvail().x - 2 * spacing) / 3;
        constexpr const char* ids[] = {"##x", "##y", "##z"};
        constexpr const char* formats[] = {"X %.3f", "Y %.3f", "Z %.3f"};
        for (int axis = 0; axis < 3; ++axis) {
            if (inlineAxes && axis)
                ImGui::SameLine(0, spacing);
            ImGui::SetNextItemWidth(inlineAxes ? width : -FLT_MIN);
            const bool changed = ImGui::DragFloat(ids[axis], &vector[axis], speed, 0, 0, formats[axis]);
            const bool commit = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
            if (changed)
                editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, entity.identity.id, value); });
            if (commit)
                editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
        }
        ImGui::PopID();
    };
    drag("Position", value.position, 0.01f);
    drag("Rotation (deg)", value.rotation_deg, 0.25f);
    drag("Scale", value.scale, 0.01f);
}

bool section(SceneEditor& editor, const char* title, ImGuiTreeNodeFlags flags = 0) {
    const bool open = ImGui::CollapsingHeader(title, flags);
    if (!open && ImGui::IsItemToggledOpen())
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
    return open;
}

}

void InspectorPanel::meshInspector(SceneEditor& editor, SceneEntity& entity) {
    if (ImGui::Button(entity.mesh ? "Edit Mesh" : "Add Mesh")) {
        meshDraft_ = entity.mesh ? entity.mesh->mesh : std::string{};
        editor.error.clear();
        ImGui::OpenPopup("Mesh");
    }
    if (ImGui::BeginPopup("Mesh")) {
        if (ImGui::IsWindowAppearing())
            ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputText("Alias or path", &meshDraft_, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::BeginDisabled(meshDraft_.empty());
        const bool apply = ImGui::Button("Apply");
        ImGui::EndDisabled();
        if ((apply || enter) && !meshDraft_.empty()) {
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{meshDraft_, {}, {}}}); });
            if (editor.error.empty())
                ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            editor.error.clear();
            ImGui::CloseCurrentPopup();
        }
        if (entity.mesh && ImGui::Button("Remove Mesh")) {
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, {}}); });
            if (editor.error.empty())
                ImGui::CloseCurrentPopup();
        }
        if (!editor.error.empty())
            ImGui::TextWrapped("%s", editor.error.c_str());
        ImGui::EndPopup();
    }
    if (const auto& mesh = entity.mesh) {
        auto color = mesh->base_color;
        field("Base Color");
        const bool changed = ImGui::ColorEdit4("##base-color", glm::value_ptr(color), ImGuiColorEditFlags_Float |
            (ImGui::CalcItemWidth() < ImGui::GetFontSize() * 12 ? ImGuiColorEditFlags_NoInputs : 0));
        previewItem(editor, changed, SetMesh{entity.identity.id, MeshEdit{{}, color, {}}});
        bool visible = mesh->visible;
        if (ImGui::Checkbox("Visible", &visible))
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{{}, {}, visible}}); });
    }
}

namespace {
void lightInspector(SceneEditor& editor, SceneEntity& entity) {
    if (!entity.light) {
        if (ImGui::Button("Add Light"))
            editor.edit([&](CommandBus& bus) { bus.execute(SetLight{entity.identity.id, LightEdit{}}); });
        return;
    }
    auto light = *entity.light;
    int type = light.type;
    field("Type");
    if (ImGui::Combo("##type", &type, "Directional\0Point\0")) {
        light.type = static_cast<LightComponent::Type>(type);
        editor.edit([&](CommandBus& bus) {
            bus.execute(SetLight{entity.identity.id, LightEdit{light.type, {}, {}, {}}});
        });
    }
    field("Color");
    const bool color = ImGui::ColorEdit3("##light-color", glm::value_ptr(light.color), ImGuiColorEditFlags_Float |
        (ImGui::CalcItemWidth() < ImGui::GetFontSize() * 12 ? ImGuiColorEditFlags_NoInputs : 0));
    previewItem(editor, color, SetLight{entity.identity.id, LightEdit{{}, light.color, {}, {}}});
    field("Intensity");
    const bool intensity = ImGui::DragFloat("##intensity", &light.intensity, 0.05f, 0, 10000, "%.3f", ImGuiSliderFlags_Logarithmic);
    previewItem(editor, intensity, SetLight{entity.identity.id, LightEdit{{}, {}, light.intensity, {}}});
    if (light.type == LightComponent::Point) {
        field("Range");
        const bool range = ImGui::DragFloat("##range", &light.range, 0.05f, 0.001f, 10000, "%.3f", ImGuiSliderFlags_Logarithmic);
        previewItem(editor, range, SetLight{entity.identity.id, LightEdit{{}, {}, {}, light.range}});
    }
    if (ImGui::SmallButton("Remove Light"))
        editor.edit([&](CommandBus& bus) { bus.execute(SetLight{entity.identity.id, {}}); });
}
}

void InspectorPanel::inspectEntity(SceneEditor& editor) {
    auto entity = editor.document->scene.entity(editor.selected);
    const auto& id = entity.identity.id;
    ImGui::PushID(id.c_str());
    ImGui::TextWrapped("%s", entity.identity.name.c_str());
    ImGui::TextWrapped("ID: %s", id.c_str());
    if (ImGui::SmallButton("Copy ID"))
        ImGui::SetClipboardText(id.c_str());
    ImGui::SetItemTooltip("%s", id.c_str());
    field("Name");
    if (ImGui::InputText("##name", &entity.identity.name, ImGuiInputTextFlags_EnterReturnsTrue) &&
        !entity.identity.name.empty())
        editor.edit([&](CommandBus& bus) { bus.execute(SetMetadata{id, entity.identity.name}); });
    if (section(editor, "Transform", ImGuiTreeNodeFlags_DefaultOpen))
        transformInspector(editor, entity);
    if (section(editor, "Mesh", ImGuiTreeNodeFlags_DefaultOpen))
        meshInspector(editor, entity);
    if (section(editor, "Light", ImGuiTreeNodeFlags_DefaultOpen))
        lightInspector(editor, entity);
    ImGui::PopID();
}
}
