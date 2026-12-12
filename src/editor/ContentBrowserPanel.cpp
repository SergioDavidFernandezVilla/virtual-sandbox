#include "editor/ContentBrowserPanel.hpp"
#include "editor/EditorTheme.hpp"
#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <cstdio>

namespace vsb {
namespace fs = std::filesystem;
namespace {
constexpr const char* fileTypes[] = {"Experiment", "Compute Shader", "Vertex Shader", "Fragment Shader", "TOML Manifest"};

}

void ContentBrowserPanel::setRoot(fs::path root) {
    scope_.clear();
    filter_.fill(0);
    root_ = std::move(root);
    snapshot_ = std::make_shared<AssetListing>();
    folder_.clear();
    selected_.clear();
    error_.clear();
    operation_ = Operation::none;
    refresh();
}

void ContentBrowserPanel::refresh() {
    index_.request(root_);
}

void ContentBrowserPanel::poll() {
    if (auto next = index_.take()) {
        snapshot_ = std::move(next);
        if (!snapshot_->folders.contains(scope_)) scope_.clear();
        if (!snapshot_->inScope(scope_,folder_)) folder_ = scope_;
        const auto& items = entries(selected_.parent_path());
        if (std::ranges::find(items, selected_, &Entry::relative) == items.end())
            selected_.clear();
    }
}

const std::vector<ContentBrowserPanel::Entry>& ContentBrowserPanel::entries(const fs::path& relative) {
    static const std::vector<Entry> empty;
    const auto found = snapshot_->folders.find(relative);
    return found == snapshot_->folders.end() ? empty : found->second;
}

void ContentBrowserPanel::navigate(const fs::path& relative) {
    if (!snapshot_->inScope(scope_,relative)) return;
    selected_.clear();
    folder_ = relative;
    error_.clear();
}

void ContentBrowserPanel::breadcrumbs(const std::string& rootName) {
    const auto chain = crumbs(scope_,folder_);
    editorTheme::Typeface mono(editorTheme::Font::mono);
    if (ImGui::SmallButton(rootName.c_str())) navigate(scope_);
    for (const auto& breadcrumb : chain) {
        const auto name = pathText(breadcrumb.filename());
        ImGui::PushID(pathText(breadcrumb).c_str());
        ImGui::SameLine();
        if (ImGui::GetContentRegionAvail().x < ImGui::CalcTextSize(name.c_str()).x+editorTheme::units(420)) {
            if (ImGui::SmallButton("...")) ImGui::OpenPopup("Path");
            if (ImGui::BeginPopup("Path")) {
                for (const auto& part : chain)
                    if (ImGui::MenuItem(pathText(part).c_str())) navigate(part);
                ImGui::EndPopup();
            }
            ImGui::PopID();
            break;
        }
        ImGui::TextDisabled(">");
        ImGui::SameLine();
        if (ImGui::SmallButton(name.c_str())) navigate(breadcrumb);
        ImGui::PopID();
    }
}

void ContentBrowserPanel::directoryTree(const fs::path& relative, std::string_view name) {
    ImGui::PushID(pathText(relative).c_str());
    auto flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
    if (relative.empty())
        flags |= ImGuiTreeNodeFlags_DefaultOpen;
    if (relative == folder_)
        flags |= ImGuiTreeNodeFlags_Selected;
    const auto expanded = ImGui::TreeNodeEx("folder", flags, "%.*s", static_cast<int>(name.size()), name.data());
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
        navigate(relative);
    if (expanded) {
        for (const auto& entry : entries(relative))
            if (entry.directory)
                directoryTree(entry.relative, pathText(entry.relative.filename()));
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void ContentBrowserPanel::beginOperation(Operation operation, const fs::path& target, FileTemplate type) {
    operation_ = operation;
    target_ = target;
    fileType_ = type;
    name_.fill(0);
    pipeline_.fill(0);
    if (operation == Operation::rename)
        std::snprintf(name_.data(), name_.size(), "%s", pathText(target.filename()).c_str());
    openModal_ = true;
    error_.clear();
}

void ContentBrowserPanel::newScene() {
    beginOperation(Operation::scene, folder_);
}

void ContentBrowserPanel::contextMenu(const fs::path& target, bool directory) {
    const auto parent = directory ? target : target.parent_path();
    if (ImGui::MenuItem("New Folder"))
        beginOperation(Operation::folder, parent);
    if (ImGui::MenuItem("New Scene..."))
        beginOperation(Operation::scene, parent);
    if (ImGui::MenuItem("New Experiment"))
        beginOperation(Operation::file, parent, FileTemplate::Experiment);
    if (ImGui::MenuItem("New Compute Shader"))
        beginOperation(Operation::file, parent, FileTemplate::ComputeShader);
    if (!target.empty()) {
        ImGui::Separator();
        if (ImGui::MenuItem("Rename", "F2"))
            beginOperation(Operation::rename, target);
        if (ImGui::MenuItem("Delete"))
            beginOperation(Operation::remove, target);
        if (ImGui::MenuItem("Copy Relative Path"))
            ImGui::SetClipboardText(pathText(target).c_str());
    }
}

void ContentBrowserPanel::modal(std::optional<EditorAction>& action) {
    if (openModal_) {
        ImGui::OpenPopup("Asset operation");
        openModal_ = false;
    }
    if (!ImGui::BeginPopupModal("Asset operation", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        return;
    const bool removing = operation_ == Operation::remove;
    if (removing) {
        ImGui::TextWrapped("Permanently delete %s and any contents?", pathText(target_).c_str());
    } else {
        if (operation_ == Operation::file) {
            int type = static_cast<int>(fileType_);
            if (ImGui::Combo("Template", &type, fileTypes, IM_ARRAYSIZE(fileTypes)))
                fileType_ = static_cast<FileTemplate>(type);
        }
        ImGui::InputText("Name", name_.data(), name_.size());
        if (operation_ == Operation::scene) {
            ImGui::TextWrapped("Destination: %s", target_.empty() ? "." : pathText(target_).c_str());
            ImGui::InputTextWithHint("Pipeline", "Project-relative .toml (optional)", pipeline_.data(), pipeline_.size());
            ImGui::TextDisabled("Leave empty to include an ECS pipeline and cube mesh.");
        }
    }
    if (!error_.empty())
        ImGui::TextWrapped("%s", error_.c_str());
    if (ImGui::Button(removing ? "Delete" : operation_ == Operation::rename ? "Rename" : "Create")) {
        AssetResult result;
        switch (operation_) {
        case Operation::folder: result = AssetOps::create_folder(root_, target_, name_.data()); break;
        case Operation::file: result = AssetOps::create_file_from_template(root_, target_, name_.data(), fileType_); break;
        case Operation::scene: result = AssetOps::create_scene(root_, target_, name_.data(), pathFromText(pipeline_.data())); break;
        case Operation::rename: result = AssetOps::rename_entry(root_, target_, name_.data()); break;
        case Operation::remove: result = AssetOps::delete_entry(root_, target_); break;
        case Operation::none: break;
        }
        if (result) {
            if (operation_ == Operation::scene)
                action = EditorAction{EditorActionKind::loadExperiment, result.path};
            selected_ = removing ? fs::path{} : result.path.lexically_relative(root_);
            std::error_code status;
            if (!AssetOps::resolve(root_, folder_) || !fs::is_directory(root_ / folder_, status))
                navigate(target_.parent_path());
            refresh();
            ImGui::CloseCurrentPopup();
        } else {
            error_ = std::move(result.error);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        error_.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

}
