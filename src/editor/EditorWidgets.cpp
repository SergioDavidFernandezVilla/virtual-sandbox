#include "editor/EditorWidgets.hpp"
#include "editor/SceneEditor.hpp"
#include "editor/EditorTheme.hpp"
#include <algorithm>

namespace vsb::widgets {
bool card(const char* title, bool* keep) {
    editorTheme::Typeface bold(editorTheme::Font::strong);
    ImGui::PushStyleColor(ImGuiCol_Header,editorTheme::elevated);
    const bool open = keep ? ImGui::CollapsingHeader(title,keep,ImGuiTreeNodeFlags_DefaultOpen)
                           : ImGui::CollapsingHeader(title,ImGuiTreeNodeFlags_DefaultOpen);
    ImGui::PopStyleColor();
    return open;
}

void outline() {
    const bool active = ImGui::IsItemActive() || ImGui::IsItemFocused();
    if (active || ImGui::IsItemHovered())
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(),ImGui::GetItemRectMax(),
            ImGui::GetColorU32(active ? editorTheme::focus : editorTheme::inactiveFocus),ImGui::GetStyle().FrameRounding);
}

Properties::Properties(const char* id)
    : open(ImGui::BeginTable(id,2,ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
    if (open) {
        const float property = ImGui::GetWindowWidth()<editorTheme::units(255) ? .42f : .24f;
        ImGui::TableSetupColumn("Property",ImGuiTableColumnFlags_WidthStretch,property);
        ImGui::TableSetupColumn("Value",ImGuiTableColumnFlags_WidthStretch,1.f-property);
    }
}

Properties::~Properties() {
    if (open) ImGui::EndTable();
}

void field(const char* label) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    editorTheme::Typeface regular(editorTheme::Font::regular);
    ImGui::AlignTextToFramePadding();
    const bool compact = ImGui::GetWindowWidth()<editorTheme::units(255);
    if (compact) ImGui::PushTextWrapPos(0);
    ImGui::TextDisabled("%s",label);
    if (compact) ImGui::PopTextWrapPos();
    ImGui::SetItemTooltip("%s",label);
    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
}

void renderSettings(SceneEditor& editor) {
    const bool compact = ImGui::GetWindowWidth()<editorTheme::units(255);
    if (!card(compact ? "Environment & Post###environment" : "Environment & Post-processing###environment")) {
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
        editorTheme::Typeface mono(editorTheme::Font::mono);
        const bool changed = ImGui::DragFloat("##value", &value, step, 0, max, "%.3f", ImGuiSliderFlags_AlwaysClamp);
        outline();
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

Gesture axes(const char* label, float* vector, float speed, bool scale) {
    Gesture result;
    ImGui::PushID(label);
    const float unit = ImGui::GetFontSize();
    const float gap = unit*.13f;
    const float button = unit*1.1f;
    const float available = ImGui::GetContentRegionAvail().x;
    const bool stacked = available < 12*unit;
    const float width = std::max(unit,(stacked ? available-gap : (available-5*gap)/3)-button);
    constexpr const char* axes[]{"X","Y","Z"};
    constexpr unsigned colors[]{0x883f48,0x32674f,0x395f91};
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{1,ImGui::GetStyle().FramePadding.y});
    for (int axis=0; axis<3; ++axis) {
        ImGui::PushID(axis);
        if (axis && !stacked) ImGui::SameLine(0,gap);
        ImGui::PushStyleColor(ImGuiCol_Button,editorTheme::rgb(colors[axis]));
        const bool reset = ImGui::Button(axes[axis],{button,0}) && resetAxis(vector[axis],scale);
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("Reset %s %s to %d",label,axes[axis],scale ? 1 : 0);
        ImGui::SameLine(0,gap);
        ImGui::SetNextItemWidth(width);
        editorTheme::Typeface mono(editorTheme::Font::mono);
        const bool changed = ImGui::DragFloat("##axis",&vector[axis],speed,0,0,numberFormat(width/unit),
                                              ImGuiSliderFlags_NoRoundToFormat);
        outline();
        const bool finish = reset || ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive());
        ImGui::SetItemTooltip("%s %s   %.6g",label,axes[axis],vector[axis]);
        result.changed |= changed || reset;
        result.finish |= finish;
        ImGui::PopID();
    }
    ImGui::PopStyleVar();
    ImGui::PopID();
    return result;
}

void transform(SceneEditor& editor, SceneEntity& entity) {
    Properties grid("transform");
    if (!grid.open) return;
    auto& value = entity.transform;
    const auto row = [&](const char* label, glm::vec3& vector, float speed, bool scale=false) {
        field(label);
        const auto result = axes(label,&vector.x,speed,scale);
        if (result.changed)
            editor.edit([&](CommandBus& bus) { bus.preview(PreviewSource::inspector,entity.identity.id,value); });
        if (result.finish)
            editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
    };
    row("Position",value.position,.01f);
    row("Rotation",value.rotation_deg,.25f);
    row("Scale",value.scale,.01f,true);
}
}
