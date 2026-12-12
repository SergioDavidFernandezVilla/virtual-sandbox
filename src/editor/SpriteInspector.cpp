#include "editor/EditorWidgets.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/InspectorPanel.hpp"
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
void InspectorPanel::spriteInspector(SceneEditor& editor, SceneEntity& entity) {
    auto sprite = *entity.sprite2D;
    const auto& id = entity.identity.id;
    widgets::Properties grid("sprite-fields");
    if (!grid.open) return;
    const auto field = [](const char* title, const char* idLabel) {
        widgets::field(title);
        return idLabel;
    };
    const auto edit = [&](bool changed) {
        widgets::outline();
        const bool finish = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        if (changed)
            editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, SetSprite2D{id, sprite}); });
        if (finish)
            editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
    };
    ImGui::PushID("sprite");
    if (ImGui::BeginCombo(field("Shape","##Shape"), shapeNames2D[static_cast<unsigned>(sprite.kind)])) {
        for (unsigned i = 0; i < std::size(shapeNames2D); ++i) {
            const auto shape = static_cast<Shape2D>(i);
            if (shape == Shape2D::heatmap && sprite.binding().empty()) continue;
            if (ImGui::Selectable(shapeNames2D[i], shape == sprite.kind)) {
                sprite.kind = shape;
                if (shape != Shape2D::heatmap && shape != Shape2D::quad) {
                    sprite.texture.clear();
                    sprite.textureFile.clear();
                }
                editor.edit([&](CommandBus& bus) { bus.execute(SetSprite2D{id, sprite}); });
            }
        }
        ImGui::EndCombo();
    }
    edit(ImGui::Checkbox(field("Visible","##Visible"), &sprite.visible));
    editorTheme::Typeface mono(editorTheme::Font::mono);
    edit(ImGui::DragFloat2(field("Size","##Size"), glm::value_ptr(sprite.size), .25f, .001f, 1e6f));
    edit(ImGui::ColorEdit4(field("Tint","##Tint"), glm::value_ptr(sprite.color)));
    edit(ImGui::DragInt(field("Layer","##Layer"), &sprite.layer));
    edit(ImGui::DragInt(field("Z order","##Z order"), &sprite.zOrder));
    if (sprite.kind == Shape2D::line)
        edit(ImGui::DragFloat2(field("End","##End"), glm::value_ptr(sprite.end)));
    if (sprite.kind == Shape2D::line || sprite.kind == Shape2D::ring)
        edit(ImGui::DragFloat(field("Thickness","##Thickness"), &sprite.thickness, .1f, .001f, 1e6f));
    if (sprite.kind == Shape2D::roundedRect)
        edit(ImGui::DragFloat(field("Radius","##Radius"), &sprite.radius, .1f, 0, 1e6f));
    if (!sprite.binding().empty()) {
        widgets::field("Texture");
        ImGui::TextWrapped("%s", sprite.binding().c_str());
        edit(ImGui::DragFloat4(field("UV","##UV"), glm::value_ptr(sprite.uv), .01f));
        if (ImGui::SmallButton("Clear texture")) {
            sprite.texture.clear();
            sprite.textureFile.clear();
            sprite.kind = Shape2D::quad;
            editor.edit([&](CommandBus& bus) { bus.execute(SetSprite2D{id, sprite}); });
        }
    }
    ImGui::PopID();
}
}
