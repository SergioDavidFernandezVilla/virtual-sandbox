#include "editor/EditorIcons.hpp"
#include "editor/HierarchyPanel.hpp"
#include <imgui.h>
#include "editor/AssetIndex.hpp"
#include "editor/EditorTheme.hpp"
#include "core/PathText.hpp"
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>

namespace vsb {
namespace {
constexpr const char* dragType = "VSB_SCENE_ENTITY";

CreateEntity child(std::string parent, std::string name) {
    SceneEntity value;
    value.identity.name = std::move(name);
    value.parent = std::move(parent);
    return {std::move(value)};
}
}

void HierarchyPanel::acceptDrop(std::string parent) {
    if (!ImGui::BeginDragDropTarget())
        return;
    if (const auto* payload = ImGui::AcceptDragDropPayload(dragType)) {
        const auto* id = static_cast<const char*>(payload->Data);
        pending_ = ReparentEntity{std::string(id, static_cast<std::size_t>(payload->DataSize)),
                                  std::move(parent), true};
    }
    ImGui::EndDragDropTarget();
}

void HierarchyPanel::node(SceneEditor& editor, const std::string& id) {
    const auto& scene = editor.document->scene;
    if (!filter_.empty() && !matches_.contains(id))
        return;
    const auto entity = scene.entity(id);
    const auto& kids = scene.hierarchy(id).children_ids;
    ImGui::PushID(id.c_str());
    auto flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth |
                 ImGuiTreeNodeFlags_DefaultOpen;
    if (id == editor.selected)
        flags |= ImGuiTreeNodeFlags_Selected;
    if (kids.empty())
        flags |= ImGuiTreeNodeFlags_Leaf;
    if (!filter_.empty())
        ImGui::SetNextItemOpen(true);
    const float u = ImGui::GetFontSize();
    const auto pos = ImGui::GetCursorScreenPos();
    const float right = pos.x+ImGui::GetContentRegionAvail().x;
    ImGui::PushClipRect(pos,{right-1.7f*u,pos.y+u+6},true);
    const bool open = ImGui::TreeNodeEx("##entity", flags, "      %s", entity.identity.name.c_str());
    ImGui::PopClipRect();
    const auto icon = entity.mesh ? Icon::mesh : entity.light ? Icon::light : entity.sprite2D ? Icon::sprite :
                      kids.empty() ? Icon::node : Icon::folder;
    drawIcon(icon,{pos.x+1.85f*u,pos.y+.5f*u},ImGui::GetColorU32(entity.light ?
        ImVec4{1,.79f,.46f,1} : ImVec4{.59f,.79f,.94f,1}));
    ImGui::SetItemTooltip("%s",entity.identity.name.c_str());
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
        if (ImGui::MenuItem("Duplicate", "Ctrl+D"))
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
    ImGui::SameLine();
    ImGui::SetCursorScreenPos({right-1.55f*u,pos.y});
    if (entity.mesh || entity.sprite2D) {
        const bool visible = (entity.mesh && entity.mesh->visible) || (entity.sprite2D && entity.sprite2D->visible);
        if (ImGui::InvisibleButton("##visibility",{1.5f*u,u})) {
            if (entity.mesh) visibility_.push_back(SetMesh{id,MeshEdit{{},{},!visible}});
            if (auto sprite = entity.sprite2D) {
                sprite->visible = !visible;
                visibility_.push_back(SetSprite2D{id,*sprite});
            }
        }
        drawIcon(visible ? Icon::eye : Icon::hidden,{right-.8f*u,pos.y+.5f*u},
            ImGui::GetColorU32(ImGui::IsItemHovered() ? editorTheme::text : editorTheme::secondary));
        ImGui::SetItemTooltip("%s",visible ? "Hide" : "Show");
    } else {
        ImGui::TextDisabled(" -");
        ImGui::SetItemTooltip("No visibility property");
    }
    if (open) {
        for (const auto& kid : kids)
            node(editor, kid);
        if (!kids.empty())
            ImGui::GetWindowDrawList()->AddLine({pos.x+u*.5f,pos.y+u},{pos.x+u*.5f,ImGui::GetCursorScreenPos().y-4},
                                                ImGui::GetColorU32(ImGuiCol_Separator));
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void HierarchyPanel::draw(SceneEditor& editor) {
    auto& scene = editor.document->scene;
    if (iconButton(Icon::camera,editor.view2D ? "2D camera" : "3D camera",editor.selected.empty()))
        editor.select({});
    ImGui::SameLine();
    if (ImGui::Button("+ Entity"))
        ImGui::OpenPopup("Create entity");
    if (ImGui::BeginPopup("Create entity")) {
        if (ImGui::MenuItem("Empty")) pending_ = child({},"Entity");
        if (ImGui::BeginMenu("Mesh")) {
            bool found = false;
            if (editor.assets) for (const auto& file : editor.assets->files) {
                if (assetKind(file)!=AssetKind::model) continue;
                found = true;
                if (ImGui::MenuItem(pathText(file).c_str())) {
                    editor.edit([&](CommandBus&) {
                        auto item = child({},pathText(file.stem()));
                        const auto base = std::filesystem::canonical(editor.document->source.parent_path());
                        const auto path = checkedAsset(editor.assetRoot,file);
                        item.value.mesh.emplace().mesh = pathText(path.lexically_relative(base));
                        pending_ = item;
                    });
                }
            }
            if (!found) ImGui::TextDisabled("No indexed models");
            ImGui::EndMenu();
        }
        for (auto type : {LightComponent::Directional,LightComponent::Point}) {
            const auto* name = type==LightComponent::Directional ? "Directional Light" : "Point Light";
            if (ImGui::MenuItem(name)) {
                auto item = child({},name);
                item.value.light.emplace().type = type;
                pending_ = item;
            }
        }
        if (ImGui::MenuItem("Sprite2D")) {
            auto item = child({},"Sprite2D");
            item.value.sprite2D.emplace().size = {64,64};
            pending_ = item;
        }
        ImGui::EndPopup();
    }
    if (scene.roots().empty())
        ImGui::TextDisabled("This scene has no entities.");
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##filter", "Search hierarchy", &filter_);
    matches_.clear();
    if (!filter_.empty()) {
        ImGui::PushID("filtered");
        for (auto id : scene.orderedIds()) {
            const auto name = scene.entity(id).identity.name;
            if (ImStristr(id.c_str(), nullptr, filter_.c_str(), nullptr) || ImStristr(name.c_str(), nullptr, filter_.c_str(), nullptr))
                while (!id.empty() && matches_.insert(id).second)
                    id = scene.hierarchy(id).parent_id;
        }
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{6,editorTheme::units(8)});
    for (const auto& id : scene.roots())
        node(editor, id);
    ImGui::PopStyleVar();
    if (!visibility_.empty()) {
        editor.edit([&](CommandBus& bus) { bus.execute(visibility_); });
        visibility_.clear();
    }
    if (!filter_.empty())
        ImGui::PopID();
    if (!scene.contains(rename_))
        rename_.clear();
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
    editor.sceneShortcuts();
    if (pending_) {
        if (const auto* move = std::get_if<ReparentEntity>(&*pending_); move && !scene.contains(move->id))
            pending_.reset();
    }
    if (pending_ || !duplicate_.empty()) {
        editor.edit([&](CommandBus& bus) {
            const auto created = pending_ ? bus.execute(*pending_) : bus.execute(duplicateSubtree(scene, duplicate_));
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
