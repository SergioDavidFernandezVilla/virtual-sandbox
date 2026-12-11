#include "editor/HierarchyPanel.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>
#include <unordered_map>

namespace vsb {
namespace {
constexpr const char* dragType = "VSB_SCENE_ENTITY";

CreateEntity child(std::string parent, std::string name) {
    SceneEntity value;
    value.identity.name = std::move(name);
    value.parent = std::move(parent);
    return {std::move(value)};
}

BatchCommand copies(const Scene& scene, const std::string& root) {
    std::unordered_map<std::string, std::string> ids;
    BatchCommand batch;
    for (const auto& id : scene.orderedIds(root)) {
        auto entity = scene.entity(id);
        auto copyId = id + "_copy";
        for (unsigned suffix = 2; scene.contains(copyId); ++suffix)
            copyId = id + "_copy_" + std::to_string(suffix);
        ids[id] = copyId;
        entity.identity.id = copyId;
        if (id == root)
            entity.identity.name += " Copy";
        else
            entity.parent = ids.at(entity.parent);
        batch.emplace_back(CreateEntity{std::move(entity)});
    }
    return batch;
}
}

void HierarchyPanel::acceptDrop(std::string parent) {
    if (!ImGui::BeginDragDropTarget())
        return;
    if (const auto* payload = ImGui::AcceptDragDropPayload(dragType)) {
        const auto* id = static_cast<const char*>(payload->Data);
        pending_ = ReparentEntity{std::string(id, static_cast<std::size_t>(payload->DataSize)),
                                  std::move(parent)};
    }
    ImGui::EndDragDropTarget();
}

void HierarchyPanel::node(SceneEditor& editor, const std::string& id) {
    const auto& scene = editor.document->scene;
    const auto entity = scene.entity(id);
    const auto& kids = scene.hierarchy(id).children_ids;
    ImGui::PushID(id.c_str());
    auto flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                 ImGuiTreeNodeFlags_DefaultOpen;
    if (id == editor.selected)
        flags |= ImGuiTreeNodeFlags_Selected;
    if (kids.empty())
        flags |= ImGuiTreeNodeFlags_Leaf;
    const bool open = ImGui::TreeNodeEx("##entity", flags, "%s", entity.identity.name.c_str());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
        editor.select(id);
    if (ImGui::BeginDragDropSource()) {
        ImGui::SetDragDropPayload(dragType, id.data(), id.size());
        ImGui::TextUnformatted(entity.identity.name.c_str());
        ImGui::EndDragDropSource();
    }
    acceptDrop(id);
    if (ImGui::BeginPopupContextItem("Entity actions")) {
        if (ImGui::MenuItem("Create Child"))
            pending_ = child(id, "Entity");
        if (ImGui::MenuItem("Duplicate"))
            duplicate_ = id;
        if (ImGui::MenuItem("Rename")) {
            rename_ = id;
            name_ = entity.identity.name;
            focusRename_ = true;
        }
        if (ImGui::MenuItem("Delete", "Del"))
            pending_ = DeleteEntity{id};
        ImGui::EndPopup();
    }
    if (open) {
        for (const auto& kid : kids)
            node(editor, kid);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void HierarchyPanel::draw(SceneEditor& editor) {
    auto& scene = editor.document->scene;
    if (ImGui::SmallButton("Create Entity"))
        pending_ = child({}, "Entity");
    if (scene.roots().empty())
        ImGui::TextDisabled("This scene has no entities.");
    for (const auto& id : scene.roots())
        node(editor, id);
    if (!rename_.empty() && scene.contains(rename_)) {
        if (focusRename_) {
            ImGui::SetKeyboardFocusHere();
            focusRename_ = false;
        }
        if (ImGui::InputText("Rename", &name_, ImGuiInputTextFlags_EnterReturnsTrue) && !name_.empty()) {
            pending_ = SetMetadata{rename_, name_};
            rename_.clear();
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            rename_.clear();
        }
    }
    const auto area = ImGui::GetContentRegionAvail();
    if (ImGui::IsDragDropActive())
        ImGui::TextDisabled("Drop here to move to root");
    ImGui::InvisibleButton("##root-drop", {area.x, glm::max(24.0f, ImGui::GetContentRegionAvail().y)});
    acceptDrop({});
    editor.historyShortcuts();
    if (!editor.selected.empty() && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput &&
        !ImGui::IsAnyItemActive() && !ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) &&
        ImGui::Shortcut(ImGuiKey_Delete))
        pending_ = DeleteEntity{editor.selected};
    if (pending_ || !duplicate_.empty()) {
        editor.edit([&](CommandBus& bus) {
            const auto created = pending_ ? bus.execute(*pending_) : bus.execute(copies(scene, duplicate_));
            if (!created.empty())
                editor.select(created.front());
            else if (!scene.contains(editor.selected))
                editor.select({});
        });
        pending_.reset();
        duplicate_.clear();
    }
}
}
