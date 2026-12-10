#include "editor/ContentBrowserPanel.hpp"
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

const char* badge(const fs::path& path, bool directory) {
    if (directory)
        return "[DIR]";
    auto extension = pathText(path.extension());
    for (auto& c : extension)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (extension == ".toml") return "[TOML]";
    if (extension == ".comp" || extension == ".slang" || extension == ".vert" ||
        extension == ".frag" || extension == ".glsl") return "[SHADER]";
    if (extension == ".hdr" || extension == ".png" || extension == ".jpg" || extension == ".jpeg") return "[TEX]";
    if (extension == ".gltf" || extension == ".glb") return "[MESH]";
    if (extension == ".bin") return "[BIN]";
    return "[FILE]";
}
}

void ContentBrowserPanel::setRoot(fs::path root) {
    root_ = std::move(root);
    folder_.clear();
    selected_.clear();
    error_.clear();
    operation_ = Operation::none;
    refresh();
}

void ContentBrowserPanel::refresh() {
    directories_.clear();
    experiments_.clear();
    if (root_.empty())
        return;
    std::error_code error;
    const auto base = root_ / "experiments";
    if (AssetOps::resolve(root_, "experiments") && fs::is_directory(base, error)) {
        fs::recursive_directory_iterator it(base, fs::directory_options::skip_permission_denied, error), end;
        for (; it != end && !error; it.increment(error)) {
            const auto relative = it->path().lexically_relative(root_);
            if (it->is_directory(error) && !AssetOps::resolve(root_, relative))
                it.disable_recursion_pending();
            if (!error && (relative.filename() == "experiment.toml" || isScenePath(relative)) && it->is_regular_file(error) &&
                AssetOps::resolve(root_, relative))
                experiments_.push_back(relative);
        }
    }
    if (AssetOps::resolve(root_, "experiment.toml") && fs::is_regular_file(root_ / "experiment.toml", error))
        experiments_.emplace_back("experiment.toml");
    for (const auto& entry : entries({}))
        if (!entry.directory && entry.relative.filename() != "project.vsb.toml" && isScenePath(entry.relative))
            experiments_.push_back(entry.relative);
    std::ranges::sort(experiments_);
}

const std::vector<ContentBrowserPanel::Entry>& ContentBrowserPanel::entries(const fs::path& relative) {
    auto [cached, inserted] = directories_.try_emplace(relative);
    auto& result = cached->second;
    if (!inserted)
        return result;
    const auto path = AssetOps::resolve(root_, relative);
    if (!path) {
        error_ = path.error;
        return result;
    }
    std::error_code error;
    fs::directory_iterator it(path.path, error), end;
    for (; it != end && !error; it.increment(error)) {
        const auto item = relative / it->path().filename();
        if (it->is_symlink(error) || !AssetOps::resolve(root_, item))
            continue;
        const bool directory = it->is_directory(error);
        if (!error)
            result.push_back({item, directory});
    }
    if (error)
        error_ = error.message();
    std::ranges::sort(result, [](const Entry& a, const Entry& b) {
        return a.directory != b.directory ? a.directory : a.relative < b.relative;
    });
    return result;
}

void ContentBrowserPanel::navigate(const fs::path& relative) {
    folder_ = relative;
    error_.clear();
}

void ContentBrowserPanel::breadcrumbs(const std::string& rootName) {
    if (ImGui::SmallButton(rootName.c_str()))
        navigate({});
    const auto current = folder_;
    fs::path breadcrumb;
    for (const auto& part : current) {
        breadcrumb /= part;
        ImGui::PushID(pathText(breadcrumb).c_str());
        ImGui::SameLine();
        ImGui::TextDisabled(">");
        ImGui::SameLine();
        if (ImGui::SmallButton(pathText(part).c_str()))
            navigate(breadcrumb);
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
    if (operation == Operation::rename)
        std::snprintf(name_.data(), name_.size(), "%s", pathText(target.filename()).c_str());
    openModal_ = true;
    error_.clear();
}

void ContentBrowserPanel::contextMenu(const fs::path& target, bool directory) {
    const auto parent = directory ? target : target.parent_path();
    if (ImGui::MenuItem("New Folder"))
        beginOperation(Operation::folder, parent);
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

void ContentBrowserPanel::list(std::optional<EditorAction>& action) {
    const auto current = folder_;
    const ImGuiTextFilter filter(filter_.data());
    auto valid = false;
    for (const auto& entry : entries(current)) {
        const auto filename = pathText(entry.relative.filename());
        if (!filter.PassFilter(filename.c_str()))
            continue;
        valid |= selected_ == entry.relative;
        ImGui::PushID(filename.c_str());
        const auto label = std::string(badge(entry.relative, entry.directory)) + "  " + filename;
        if (ImGui::Selectable(label.c_str(), selected_ == entry.relative, ImGuiSelectableFlags_AllowDoubleClick)) {
            selected_ = entry.relative;
            valid = true;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                if (entry.directory)
                    navigate(entry.relative);
                else if (filename == "experiment.toml" || (filename != "project.vsb.toml" && isScenePath(entry.relative)))
                    action = EditorAction{EditorActionKind::loadExperiment, root_ / selected_};
            }
        }
        if (ImGui::BeginPopupContextItem("entry")) {
            contextMenu(entry.relative, entry.directory);
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    if (ImGui::BeginPopupContextWindow("background", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
        contextMenu(current, true);
        ImGui::EndPopup();
    }
    if (valid && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false))
        beginOperation(Operation::rename, selected_);
}

void ContentBrowserPanel::modal() {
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
    }
    if (!error_.empty())
        ImGui::TextWrapped("%s", error_.c_str());
    if (ImGui::Button(removing ? "Delete" : operation_ == Operation::rename ? "Rename" : "Create")) {
        AssetResult result;
        switch (operation_) {
        case Operation::folder: result = AssetOps::create_folder(root_, target_, name_.data()); break;
        case Operation::file: result = AssetOps::create_file_from_template(root_, target_, name_.data(), fileType_); break;
        case Operation::rename: result = AssetOps::rename_entry(root_, target_, name_.data()); break;
        case Operation::remove: result = AssetOps::delete_entry(root_, target_); break;
        case Operation::none: break;
        }
        if (result) {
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

void ContentBrowserPanel::draw(const std::string& rootName, bool& visible, std::optional<EditorAction>& action) {
    if (!visible)
        return;
    if (ImGui::Begin("Content Browser", &visible)) {
        breadcrumbs(rootName);
        ImGui::BeginDisabled(folder_.empty());
        if (ImGui::Button("Up"))
            navigate(folder_.parent_path());
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("+ Folder"))
            beginOperation(Operation::folder, folder_);
        ImGui::SameLine();
        if (ImGui::Button("+ File"))
            beginOperation(Operation::file, folder_);
        ImGui::SameLine();
        if (ImGui::Button("Refresh")) {
            error_.clear();
            refresh();
        }
        if (ImGui::GetContentRegionAvail().x > 400.0f)
            ImGui::SameLine();
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Filter names", filter_.data(), filter_.size());
        if (!error_.empty() && !ImGui::IsPopupOpen("Asset operation"))
            ImGui::TextWrapped("%s", error_.c_str());
        if (ImGui::GetContentRegionAvail().x >= 320.0f) {
            const auto width = std::clamp(ImGui::GetContentRegionAvail().x * 0.27f, 102.0f, 250.0f);
            if (ImGui::BeginChild("Folders", {width, 0}, ImGuiChildFlags_Borders))
                directoryTree({}, rootName);
            ImGui::EndChild();
            ImGui::SameLine();
        }
        if (ImGui::BeginChild("Entries", {0, 0}, ImGuiChildFlags_Borders))
            list(action);
        ImGui::EndChild();
        modal();
    }
    ImGui::End();
}
}
