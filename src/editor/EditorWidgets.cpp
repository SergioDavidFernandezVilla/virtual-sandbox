#include "editor/EditorWidgets.hpp"
#include "editor/SceneEditor.hpp"
#include "editor/EditorTheme.hpp"
#include <algorithm>

namespace vsb::widgets {
Properties::Properties(const char* id)
    : open(ImGui::BeginTable(id,2,ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
    if (open) {
        ImGui::TableSetupColumn("Property",ImGuiTableColumnFlags_WidthStretch,.24f);
        ImGui::TableSetupColumn("Value",ImGuiTableColumnFlags_WidthStretch,.76f);
    }
}

Properties::~Properties() {
    if (open) ImGui::EndTable();
}

void field(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s",label);
    ImGui::SetItemTooltip("%s",label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void renderSettings(SceneEditor& editor) {
    if (!ImGui::CollapsingHeader("Environment & Post-processing", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::IsItemToggledOpen())
            editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
        return;
    }
    Properties grid("render-settings");
    if (!grid.open) return;
    auto settings = editor.document->renderSettings;
    const auto control = [&](const char* label, float& value, float step, float max) {
        field(label);
        ImGui::PushID(label);
        const bool changed = ImGui::DragFloat("##value", &value, step, 0, max, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        const bool finish = ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        if (changed)
            editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector, settings); });
        if (finish)
            editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
        ImGui::PopID();
    };
    control("Environment", settings.environmentIntensity, 0.01f, 16);
    control("Exposure", settings.exposure, 0.01f, 16);
    control("Bloom Intensity", settings.bloomIntensity, 0.005f, 4);
    control("Bloom Threshold", settings.bloomThreshold, 0.01f, 16);
    control("Bloom Knee", settings.bloomKnee, 0.005f, 1);
}

void transform(SceneEditor& editor, SceneEntity& entity) {
    Properties grid("transform");
    if (!grid.open) return;
    auto& value = entity.transform;
    const auto row = [&](const char* label, glm::vec3& vector, float speed, bool scale=false) {
        field(label);
        ImGui::PushID(label);
        const float unit = ImGui::GetFontSize();
        const float gap = unit*.13f;
        const float button = unit*1.1f;
        const float width = std::max(unit,(ImGui::GetContentRegionAvail().x-5*gap)/3-button);
        constexpr const char* axes[]{"X","Y","Z"};
        constexpr unsigned colors[]{0x883f48,0x32674f,0x395f91};
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{1,ImGui::GetStyle().FramePadding.y});
        for (int axis=0; axis<3; ++axis) {
            ImGui::PushID(axis);
            if (axis) ImGui::SameLine(0,gap);
            ImGui::PushStyleColor(ImGuiCol_Button,editorTheme::rgb(colors[axis]));
            const bool reset = ImGui::Button(axes[axis],{button,0}) && resetAxis(vector[axis],scale);
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("Reset %s %s to %d",label,axes[axis],scale ? 1 : 0);
            ImGui::SameLine(0,gap);
            ImGui::SetNextItemWidth(width);
            const bool changed = ImGui::DragFloat("##axis",&vector[axis],speed,0,0,numberFormat(width/unit),
                                                  ImGuiSliderFlags_NoRoundToFormat);
            const bool finish = reset || ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
            ImGui::SetItemTooltip("%s %s   %.6g",label,axes[axis],vector[axis]);
            if (changed || reset)
                editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector,entity.identity.id,value); });
            if (finish)
                editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
            ImGui::PopID();
        }
        ImGui::PopStyleVar();
        ImGui::PopID();
    };
    row("Position",value.position,.01f);
    row("Rotation",value.rotation_deg,.25f);
    row("Scale",value.scale,.01f,true);
}
}
