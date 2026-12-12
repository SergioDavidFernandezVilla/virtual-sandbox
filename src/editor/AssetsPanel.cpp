#include "editor/AssetsPanel.hpp"
#include "editor/ContentBrowserPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/Experiment.hpp"
#include "core/PathText.hpp"
#include "editor/Thumbnail.hpp"
#include "editor/EditorTheme.hpp"
#include <imgui_internal.h>
#include <algorithm>

namespace vsb {
namespace fs = std::filesystem;
namespace {
void assign(SceneEditor& editor, const fs::path& path, bool create) {
    auto& doc = *editor.document;
    // Normalize both existing bases, including Windows short names and drive casing.
    const auto base = fs::canonical(doc.source.parent_path());
    const auto relative = pathText(path.lexically_relative(base));
    if (relative.empty()) throw std::invalid_argument("Cannot make a scene-relative reference");
    const auto model = assetKind(path) == AssetKind::model;
    auto item = create ? SceneEntity{} : doc.scene.entity(editor.selected);
    if (model) {
        if (!item.mesh) item.mesh.emplace();
        item.mesh->mesh = relative;
    } else {
        if (!item.sprite2D) item.sprite2D.emplace().size = {64,64};
        auto& sprite = *item.sprite2D;
        sprite.kind = Shape2D::quad;
        sprite.texture.clear();
        sprite.textureFile = relative;
    }
    if (create) {
        item.identity.name = pathText(path.stem());
        editor.select(doc.commands.execute(CreateEntity{item}).front());
    } else if (model) {
        doc.commands.execute(SetMesh{editor.selected, MeshEdit{relative,{},{}}});
    } else {
        doc.commands.execute(SetSprite2D{editor.selected,item.sprite2D});
    }
}
void sameLineIfFits(const char* label) {
    const auto& style = ImGui::GetStyle();
    const float end = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float next = ImGui::GetItemRectMax().x + style.ItemSpacing.x + ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x;
    if (next <= end)
        ImGui::SameLine();
}


constexpr auto payloadType = "VSB_ASSET";
struct Drag {
    std::uint64_t generation;
    SceneDocument* document;
    std::size_t index;
};

bool compatible(const Experiment& experiment, AssetKind kind) {
    return kind == AssetKind::model || (kind == AssetKind::texture &&
        std::ranges::any_of(experiment.graph().passes, [](const auto& p) { return p.type == "render_2d"; }));
}

void apply(SceneEditor& scene, Experiment& experiment, const fs::path& file, bool create) {
    if (!compatible(experiment,assetKind(file)) || scene.temporary || !scene.document || (!create && !scene.document->scene.contains(scene.selected))) return;
    scene.edit([&](CommandBus&) { assign(scene,checkedAsset(scene.assetRoot,file),create); });
}

void badge(const AssetEntry& row, const Thumbnail& preview, ImVec2 pos, float height, float card) {
    auto* draw = ImGui::GetWindowDrawList();
    const auto kind = assetKind(row.relative);
    const float unit = ImGui::GetFontSize();
    const float width = card ? card : 3.8f*unit;
    const auto name = pathText(row.relative.filename());
    if (card) {
        draw->AddRectFilled(pos,{pos.x+card,pos.y+height},ImGui::GetColorU32(editorTheme::elevated),4);
        height -= unit+8;
        const ImVec2 label{pos.x+4,pos.y+height+4};
        ImGui::RenderTextEllipsis(draw,label,{pos.x+card-4,label.y+unit},pos.x+card-4,
                                  pos.x+card-4,name.c_str(),nullptr,nullptr);
        height -= 6;
        pos.y += 4;
    }
    const char* tag = row.directory ? "DIR" : kind == AssetKind::scene ? "SCENE" :
        kind == AssetKind::neural ? neuralBadge : kind == AssetKind::model ? "glTF" : row.relative.extension()==".slang" ? "SLANG" :
        kind == AssetKind::shader ? "GLSL" :
        kind == AssetKind::texture ? "IMG" : row.relative.extension()==".toml" ? "TOML" : "FILE";
    const float y = pos.y + (height-ImGui::GetFontSize())*.5f;
    if (preview.texture) {
        const float available = !card && kind == AssetKind::neural ? width*.45f : width;
        const float w = std::min(available,height*preview.aspect), h = w/preview.aspect;
        ImVec2 a{pos.x+(available-w)*.5f,pos.y+(height-h)*.5f};
        draw->AddImage(preview.texture,a,{a.x+w,a.y+h});
        if (kind == AssetKind::neural) {
            const ImVec2 label = card ? pos : ImVec2(pos.x+width-unit*1.85f,y);
            draw->AddText(label, ImGui::GetColorU32(ImGuiCol_Text), tag);
        }
    } else {
        const auto color = kind == AssetKind::scene ? 0x94c5ff : kind == AssetKind::shader ? 0xeabf80 :
            kind == AssetKind::model ? 0xc1a9ff : kind == AssetKind::texture ? 0x86dabb : 0xaebaca;
        draw->AddRectFilled({pos.x,y-2},{pos.x+width,y+ImGui::GetFontSize()+2},
            ImGui::GetColorU32(editorTheme::rgb(color,.12f)),4);
        draw->AddText({pos.x+(width-ImGui::CalcTextSize(tag).x)*.5f,y},ImGui::GetColorU32(editorTheme::rgb(color)),tag);
    }
    if (!card) draw->AddText({pos.x+width+ImGui::GetFontSize()*.7f,y},ImGui::GetColorU32(ImGuiCol_Text),
                  pathText(row.relative.filename()).c_str());
}
}

bool assetDrop(SceneEditor& scene, Experiment& experiment, bool instantiate) {
    const auto* data = ImGui::GetDragDropPayload();
    if (!data || !data->IsDataType(payloadType) || data->DataSize != sizeof(Drag)) return false;
    const auto drag = *static_cast<const Drag*>(data->Data);
    if (scene.temporary || !scene.document || scene.document != drag.document || !scene.assets ||
        scene.assets->generation!=drag.generation || drag.index>=scene.assets->files.size() ||
        (!instantiate && !scene.document->scene.contains(scene.selected))) return true;
    const auto& file = scene.assets->files[drag.index];
    if (!compatible(experiment,assetKind(file))) return true;
    auto* window = ImGui::GetCurrentWindow();
    if (instantiate ? ImGui::BeginDragDropTarget() :
        ImGui::BeginDragDropTargetCustom(window->InnerRect,window->GetID("##assign"))) {
        if (ImGui::AcceptDragDropPayload(payloadType)) apply(scene,experiment,file,instantiate);
        ImGui::EndDragDropTarget();
    }
    return true;
}

void ContentBrowserPanel::list(SceneEditor& scene, std::optional<EditorAction>& action) {
    if (cached_.lock()!=snapshot_ || cachedFolder_!=folder_ || cachedFilter_!=filter_.data()) {
        cached_ = snapshot_;
        cachedFolder_ = folder_;
        cachedFilter_ = filter_.data();
        rows_ = entries(folder_);
        if (!cachedFilter_.empty()) {
            const ImGuiTextFilter filter(cachedFilter_.c_str());
            std::erase_if(rows_,[&](const auto& row) { return !filter.PassFilter(pathText(row.relative.filename()).c_str()); });
            for (const auto& file : index().filter(folder_,cachedFilter_))
                if (file.parent_path()!=folder_) rows_.push_back({file,false});
        }
        ImGui::SetScrollY(0);
    }
    ImGuiListClipper clip;
    const float scale = editorTheme::units(1);
    const int columns = view_.columns(ImGui::GetContentRegionAvail().x,scale);
    const float card = view_.grid ? scale*view_.card : 0;
    const int count = static_cast<int>(rows_.size());
    clip.Begin((count+columns-1)/columns);
    while (clip.Step()) for (int i=clip.DisplayStart*columns; i<std::min(count,clip.DisplayEnd*columns); ++i) {
        if (i%columns) ImGui::SameLine();
        const auto& row = rows_[i];
        const auto& file = row.relative;
        const auto kind = assetKind(file);
        const float h = card ? card*.48f+scale*23 : ImGui::GetFontSize()*2.25f;
        const auto pos = ImGui::GetCursorScreenPos();
        ImGui::PushID(pathText(file).c_str());
        const bool pressed = ImGui::Selectable("##asset",selected_==file,ImGuiSelectableFlags_AllowDoubleClick,{card,h});
        Thumbnail image;
        if (!row.directory && (kind==AssetKind::texture || kind==AssetKind::neural))
            if (auto* source = scene.previews)
                image = source->request(root_,file,snapshot_);
        badge(row,image,pos,h,card);
        ImGui::SetItemTooltip("%s",pathText(file).c_str());
        if (pressed) {
            selected_ = file;
            if (ImGui::IsMouseDoubleClicked(0)) {
                if (row.directory) navigate(file);
                else if (!scene.temporary && (kind==AssetKind::scene || file.filename()=="experiment.toml")) {
                    action = EditorAction{EditorActionKind::loadExperiment,file};
                    action->assetRoot = root_;
                }
            }
        }
        if (!row.directory && scene.document && !scene.temporary &&
            (kind==AssetKind::model || kind==AssetKind::texture) && ImGui::BeginDragDropSource()) {
            const auto& files = index().files;
            const Drag drag{snapshot_->generation,scene.document,std::size_t(std::ranges::lower_bound(files,file)-files.begin())};
            ImGui::SetDragDropPayload(payloadType,&drag,sizeof drag,ImGuiCond_Once);
            ImGui::Text("%s  %s",kind==AssetKind::model ? "Mesh" : "Image",pathText(file.filename()).c_str());
            ImGui::TextDisabled("Inspector: assign   /   Viewport: instantiate");
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginPopupContextItem("entry")) {
            contextMenu(file,row.directory);
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (ImGui::BeginPopupContextWindow("background",ImGuiPopupFlags_MouseButtonRight|ImGuiPopupFlags_NoOpenOverItems)) {
        contextMenu(folder_,true);
        ImGui::EndPopup();
    }
    if (!selected_.empty() && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput &&
        !ImGui::IsAnyItemActive() && ImGui::Shortcut(ImGuiKey_F2)) beginOperation(Operation::rename,selected_);
}

void ContentBrowserPanel::draw(bool project, SceneEditor& scene, Experiment* experiment, bool& visible,
                               std::optional<EditorAction>& action) {
    if (!visible) return;
    if (ImGui::Begin("Assets", nullptr,ImGuiWindowFlags_NoFocusOnAppearing)) {
        const bool separate = project && index().folders.contains("experiments");
        const auto scope = [&](const char* label, bool enabled, bool active, fs::path path) {
            ImGui::BeginDisabled(!enabled);
            if (active) ImGui::PushStyleColor(ImGuiCol_Button,editorTheme::selection);
            if (ImGui::Button(label)) {
                scope_ = path;
                filter_.fill(0);
                navigate(scope_);
            }
            if (active) ImGui::PopStyleColor();
            ImGui::EndDisabled();
        };
        scope("Project",project,project && scope_.empty(),{});
        ImGui::SameLine();
        scope("Experiments",!project || separate,!project || !scope_.empty(),project ? "experiments" : "");
        const auto label = scope_.empty() ? pathText(root_.filename()) : "Experiments";
        if (folder_!=scope_) {
            sameLineIfFits(label.c_str());
            breadcrumbs(label);
        }
        sameLineIfFits("Up");
        ImGui::BeginDisabled(folder_==scope_);
        if (ImGui::Button("Up")) navigate(folder_.parent_path());
        ImGui::EndDisabled();
        sameLineIfFits("+ Folder");
        if (ImGui::Button("+ Folder")) beginOperation(Operation::folder,folder_);
        sameLineIfFits("+ File");
        if (ImGui::Button("+ File")) beginOperation(Operation::file,folder_);
        sameLineIfFits("Refresh");
        if (ImGui::Button("Refresh")) refresh();
        const auto kind = assetKind(selected_);
        ImGui::BeginDisabled(scene.temporary);
        if (kind==AssetKind::scene || selected_.filename()=="experiment.toml") {
            sameLineIfFits("Open");
            if (ImGui::Button("Open")) {
                action = EditorAction{EditorActionKind::loadExperiment,selected_};
                action->assetRoot = root_;
            }
        } else if (kind==AssetKind::model || kind==AssetKind::texture) {
            ImGui::BeginDisabled(!scene.document || !experiment || !compatible(*experiment,kind));
            sameLineIfFits("Assign");
            ImGui::BeginDisabled(scene.selected.empty());
            if (ImGui::Button("Assign")) apply(scene,*experiment,selected_,false);
            ImGui::EndDisabled();
            sameLineIfFits("Instantiate");
            if (ImGui::Button("Instantiate")) apply(scene,*experiment,selected_,true);
            ImGui::EndDisabled();
        }
        ImGui::EndDisabled();
        const float controls = editorTheme::units(373);
        if (ImGui::GetItemRectMax().x-ImGui::GetWindowPos().x+controls+editorTheme::units(12) < ImGui::GetWindowWidth())
            ImGui::SameLine(ImGui::GetWindowWidth()-controls);
        ImGui::SetNextItemWidth(editorTheme::units(156));
        ImGui::InputTextWithHint("##filter","Search assets",filter_.data(),filter_.size());
        if (!error_.empty() && !ImGui::IsPopupOpen("Asset operation")) ImGui::TextWrapped("%s",error_.c_str());
        const auto toggle = [&](const char* text,bool grid) {
            sameLineIfFits(text);
            const bool active = grid==view_.grid;
            if (active) ImGui::PushStyleColor(ImGuiCol_Button,editorTheme::selection);
            if (ImGui::Button(text)) view_.grid = grid;
            if (active) ImGui::PopStyleColor();
        };
        toggle("Grid",true);
        toggle("List",false);
        sameLineIfFits("Card size       ");
        ImGui::SetNextItemWidth(editorTheme::units(88));
        ImGui::BeginDisabled(!view_.grid);
        ImGui::SliderFloat("##size",&view_.card,72,180,"%.0f px",ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Card width");
        ImGui::EndDisabled();
        if (ImGui::GetContentRegionAvail().x>=editorTheme::units(320)) {
            if (ImGui::BeginChild("Folders",{editorTheme::units(200),0},ImGuiChildFlags_Borders))
                directoryTree(scope_,label);
            ImGui::EndChild();
            ImGui::SameLine();
        }
        if (ImGui::BeginChild("Entries",{0,0},ImGuiChildFlags_Borders)) list(scene,action);
        ImGui::EndChild();
        modal(action);
    }
    ImGui::End();
}
}
