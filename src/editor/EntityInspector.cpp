#include "editor/InspectorPanel.hpp"
#include "editor/SceneEditor.hpp"
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
namespace {
void transformInspector(SceneEditor& editor, SceneEntity& entity) {
    auto& value = entity.transform;
    bool active = false;
    bool committed = false;
    const auto drag = [&](const char* label, glm::vec3& vector, float speed) {
        const bool changed = ImGui::DragFloat3(label, glm::value_ptr(vector), speed);
        active |= ImGui::IsItemActive();
        committed |= ImGui::IsItemDeactivatedAfterEdit();
        return changed;
    };
    bool changed = drag("Position", value.position, 0.02f);
    changed |= drag("Rotation (deg)", value.rotation_deg, 0.5f);
    changed |= drag("Scale", value.scale, 0.01f);
    if (changed)
        editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, entity.identity.id, value); });
    if ((committed || !active) && editor.document->commands.previewing(PreviewSource::inspector))
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
}

void meshInspector(SceneEditor& editor, SceneEntity& entity) {
    if (!entity.mesh && !ImGui::Button("Add Mesh"))
        return;
    if (!entity.mesh)
        ImGui::OpenPopup("Mesh");
    if (entity.mesh && ImGui::Button("Edit Mesh"))
        ImGui::OpenPopup("Mesh");
    if (ImGui::BeginPopup("Mesh")) {
        auto mesh = entity.mesh.value_or(MeshComponent{});
        if (ImGui::InputText("Alias or path", &mesh.mesh, ImGuiInputTextFlags_EnterReturnsTrue) && !mesh.mesh.empty()) {
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{mesh.mesh, {}, {}}}); });
            if (editor.error.empty())
                ImGui::CloseCurrentPopup();
        }
        if (entity.mesh && ImGui::Button("Remove Mesh")) {
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, {}}); });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (const auto& mesh = entity.mesh) {
        auto color = mesh->base_color;
        ImGui::ColorEdit4("Base Color", glm::value_ptr(color), ImGuiColorEditFlags_Float);
        if (ImGui::IsItemEdited())
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{{}, color, {}}}); });
        bool visible = mesh->visible;
        if (ImGui::Checkbox("Visible", &visible))
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{{}, {}, visible}}); });
    }
}

void lightInspector(SceneEditor& editor, SceneEntity& entity) {
    if (!entity.light) {
        if (ImGui::Button("Add Light"))
            editor.edit([&](CommandBus& bus) { bus.execute(SetLight{entity.identity.id, LightEdit{}}); });
        return;
    }
    auto light = *entity.light;
    int type = light.type;
    bool changed = ImGui::Combo("Type", &type, "Directional\0Point\0");
    light.type = static_cast<LightComponent::Type>(type);
    changed |= ImGui::ColorEdit3("Color", glm::value_ptr(light.color), ImGuiColorEditFlags_Float);
    changed |= ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0, 10000);
    if (light.type == LightComponent::Point)
        changed |= ImGui::DragFloat("Range", &light.range, 0.05f, 0.001f, 10000);
    if (changed)
        editor.edit([&](CommandBus& bus) {
            bus.execute(SetLight{entity.identity.id, LightEdit{light.type, light.color, light.intensity, light.range}});
        });
    if (ImGui::SmallButton("Remove Light"))
        editor.edit([&](CommandBus& bus) { bus.execute(SetLight{entity.identity.id, {}}); });
}
}

void InspectorPanel::inspectEntity(SceneEditor& editor) {
    auto entity = editor.document->scene.entity(editor.selected);
    const auto& id = entity.identity.id;
    ImGui::PushID(id.c_str());
    ImGui::TextWrapped("ID  %s", id.c_str());
    if (ImGui::InputText("Name", &entity.identity.name, ImGuiInputTextFlags_EnterReturnsTrue) &&
        !entity.identity.name.empty())
        editor.edit([&](CommandBus& bus) { bus.execute(SetMetadata{id, entity.identity.name}); });
    ImGui::SeparatorText("Transform");
    transformInspector(editor, entity);
    ImGui::SeparatorText("Mesh");
    meshInspector(editor, entity);
    ImGui::SeparatorText("Light");
    lightInspector(editor, entity);
    ImGui::PopID();
}
}
