#include "editor/EditorWidgets.hpp"
#include "editor/InspectorPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "editor/AssetIndex.hpp"
#include "core/PathText.hpp"
#include <imgui.h>
#include "editor/EditorTheme.hpp"
#include <misc/cpp/imgui_stdlib.h>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
namespace {
using widgets::field;

template<class Edit>
void previewItem(SceneEditor& editor, bool changed, const Edit& value) {
    widgets::outline();
    const bool commit = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
    if (changed)
        editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, value); });
    if (commit)
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
}

template<class T, class Draw>
void materialField(SceneEditor& editor, SceneEntity& entity, const char* label,
                   std::optional<T> PbrMaterial::*member, T fallback, Draw draw) {
    auto material = entity.mesh->material;
    auto& override = material.*member;
    field(label);
    ImGui::PushID(label);
    bool enabled = override.has_value();
    if (ImGui::Checkbox("##override", &enabled)) {
        override = enabled ? std::optional<T>{fallback} : std::nullopt;
        MeshEdit edit;
        edit.material = material;
        editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, edit}); });
    }
    ImGui::SetItemTooltip("Override the glTF factor");
    ImGui::SameLine();
    ImGui::BeginDisabled(!enabled);
    ImGui::SetNextItemWidth(-FLT_MIN);
    auto value = override.value_or(fallback);
    editorTheme::Typeface mono(editorTheme::Font::mono);
    const bool changed = draw(value);
    if (changed) override = value;
    MeshEdit edit;
    edit.material = material;
    previewItem(editor, changed, SetMesh{entity.identity.id, edit});
    ImGui::EndDisabled();
    ImGui::PopID();
}

void materialInspector(SceneEditor& editor, SceneEntity& entity) {
    if (!widgets::card("PBR Material")) {
        if (ImGui::IsItemToggledOpen())
            editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
        return;
    }
    widgets::Properties grid("pbr-fields");
    if (!grid.open) return;
    const auto unit = [](float& value) {
        return ImGui::DragFloat("##factor", &value, 0.005f, 0, 1, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    };
    materialField(editor, entity, "Base Color", &PbrMaterial::baseColor, glm::vec4(1), [](glm::vec4& value) {
        return ImGui::ColorEdit4("##factor", glm::value_ptr(value), ImGuiColorEditFlags_Float | ImGuiColorEditFlags_NoInputs);
    });
    materialField(editor, entity, "Metallic", &PbrMaterial::metallic, 1.0f, unit);
    materialField(editor, entity, "Roughness", &PbrMaterial::roughness, 1.0f, unit);
    materialField(editor, entity, "Emissive", &PbrMaterial::emissive, glm::vec3(0), [](glm::vec3& value) {
        return ImGui::DragFloat3("##factor", glm::value_ptr(value), 0.01f, 0, 64, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    });
}

template<class Remove>
bool component(SceneEditor& editor, const char* title, Remove remove) {
    bool keep = true;
    const bool open = widgets::card(title,&keep);
    if (!keep || (!open && ImGui::IsItemToggledOpen()))
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
    if (!keep) editor.edit(remove);
    return open && keep;
}
}

void InspectorPanel::meshInspector(SceneEditor& editor, SceneEntity& entity) {
    if (entity.mesh && ImGui::Button("Edit Mesh")) {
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
            editor.edit([&](CommandBus& bus) {
                if (!editor.projectRoot.empty() && isMeshPath(meshDraft_)) {
                    const auto base = std::filesystem::canonical(editor.document->source.parent_path());
                    const auto path = (base / pathFromText(meshDraft_)).lexically_normal();
                    checkedAsset(editor.projectRoot, path.lexically_relative(editor.projectRoot));
                }
                bus.execute(SetMesh{entity.identity.id, MeshEdit{meshDraft_, {}, {}}});
            });
            if (editor.error.empty())
                ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            editor.error.clear();
            ImGui::CloseCurrentPopup();
        }
        if (!editor.error.empty())
            ImGui::TextWrapped("%s", editor.error.c_str());
        ImGui::EndPopup();
    }
    if (const auto& mesh = entity.mesh) {
        widgets::Properties grid("mesh-fields");
        if (!grid.open) return;
        auto color = mesh->base_color;
        field("Base Color");
        editorTheme::Typeface mono(editorTheme::Font::mono);
        const bool changed = ImGui::ColorEdit4("##base-color", glm::value_ptr(color), ImGuiColorEditFlags_Float |
            (ImGui::CalcItemWidth() < ImGui::GetFontSize() * 12 ? ImGuiColorEditFlags_NoInputs : 0));
        previewItem(editor, changed, SetMesh{entity.identity.id, MeshEdit{{}, color, {}}});
        bool visible = mesh->visible;
        field("Visible");
        if (ImGui::Checkbox("##visible", &visible))
            editor.edit([&](CommandBus& bus) { bus.execute(SetMesh{entity.identity.id, MeshEdit{{}, {}, visible}}); });
    }
}

namespace {
void lightInspector(SceneEditor& editor, SceneEntity& entity) {
    widgets::Properties grid("light-fields");
    if (!grid.open) return;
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
    editorTheme::Typeface mono(editorTheme::Font::mono);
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
    } else if (editor.pbrInspector) {
        field("Casts Shadow");
        if (ImGui::Checkbox("##casts-shadow", &light.castsShadow)) {
            LightEdit edit;
            edit.castsShadow = light.castsShadow;
            editor.edit([&](CommandBus& bus) { bus.execute(SetLight{entity.identity.id, edit}); });
        }
        field("Shadow Bias");
        const bool depth = ImGui::DragFloat("##depth-bias", &light.shadowBias, 0.0001f, 0, 0.1f,
                                            "%.5f", ImGuiSliderFlags_AlwaysClamp);
        LightEdit depthEdit;
        depthEdit.shadowBias = light.shadowBias;
        previewItem(editor, depth, SetLight{entity.identity.id, depthEdit});
        field("Normal Bias");
        const bool normal = ImGui::DragFloat("##normal-bias", &light.normalBias, 0.001f, 0, 1,
                                             "%.4f", ImGuiSliderFlags_AlwaysClamp);
        LightEdit normalEdit;
        normalEdit.normalBias = light.normalBias;
        previewItem(editor, normal, SetLight{entity.identity.id, normalEdit});
    }
}
}

void InspectorPanel::inspectEntity(SceneEditor& editor) {
    auto entity = editor.document->scene.entity(editor.selected);
    const auto& id = entity.identity.id;
    ImGui::PushID(id.c_str());
    const float edge = ImGui::GetCursorPosX()+ImGui::GetContentRegionAvail().x-
                       ImGui::CalcTextSize("Copy ID").x-2*ImGui::GetStyle().FramePadding.x;
    const auto pos = ImGui::GetCursorScreenPos();
    ImGui::PushClipRect(pos,{ImGui::GetWindowPos().x+edge-4,pos.y+ImGui::GetFrameHeight()},true);
    ImGui::TextDisabled("ID   %s",id.c_str());
    ImGui::PopClipRect();
    ImGui::SameLine(edge);
    if (ImGui::SmallButton("Copy ID"))
        ImGui::SetClipboardText(id.c_str());
    ImGui::SetItemTooltip("%s", id.c_str());
    if (widgets::Properties grid("metadata"); grid.open) {
        field("Name");
        editorTheme::Typeface bold(editorTheme::Font::strong);
        if (ImGui::InputText("##name", &entity.identity.name, ImGuiInputTextFlags_EnterReturnsTrue) &&
            !entity.identity.name.empty())
            editor.edit([&](CommandBus& bus) { bus.execute(SetMetadata{id, entity.identity.name}); });
    }
    ImGui::BeginDisabled(entity.mesh && entity.sprite2D && entity.light);
    if (ImGui::Button("+ Add Component"))
        ImGui::OpenPopup("Add");
    ImGui::EndDisabled();
    bool addMesh = false;
    if (ImGui::BeginPopup("Add")) {
        if (!entity.light && ImGui::MenuItem("Light"))
            editor.edit([&](CommandBus& bus) { bus.execute(SetLight{id, LightEdit{}}); });
        if (!entity.sprite2D && ImGui::MenuItem("Sprite2D")) {
            Sprite2DComponent sprite;
            sprite.size = {64,64};
            editor.edit([&](CommandBus& bus) { bus.execute(SetSprite2D{id, sprite}); });
        }
        addMesh = !entity.mesh && ImGui::MenuItem("Mesh...");
        ImGui::EndPopup();
    }
    if (addMesh) {
        meshDraft_.clear();
        ImGui::OpenPopup("Mesh");
    }
    if (widgets::card("Transform"))
        widgets::transform(editor,entity);
    else if (ImGui::IsItemToggledOpen())
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
    if (entity.sprite2D && component(editor,"Sprite2D",[&](CommandBus& bus) { bus.execute(SetSprite2D{id,{}}); }))
        spriteInspector(editor,entity);
    if (!entity.mesh || component(editor,"Mesh",[&](CommandBus& bus) { bus.execute(SetMesh{id,{}}); })) {
        meshInspector(editor,entity);
        if (entity.mesh && editor.pbrInspector)
            materialInspector(editor, entity);
    }
    if (entity.light && component(editor,"Light",[&](CommandBus& bus) { bus.execute(SetLight{id,{}}); }))
        lightInspector(editor,entity);
    ImGui::PopID();
}
}
