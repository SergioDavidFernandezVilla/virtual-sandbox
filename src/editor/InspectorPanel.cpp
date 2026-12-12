#include "editor/AssetsPanel.hpp"
#include "editor/InspectorPanel.hpp"
#include "editor/EditorWidgets.hpp"
#include "core/PathText.hpp"
#include "editor/ContentBrowserPanel.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include "editor/EditorTheme.hpp"
#include <fstream>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
namespace fs = std::filesystem;
namespace {
bool textFile(const fs::path& path) {
    const auto extension = path.extension();
    return extension == ".toml" || extension == ".comp" || extension == ".vert" ||
        extension == ".frag" || extension == ".glsl" || extension == ".slang";
}
}

void InspectorPanel::outliner(const std::string& title, Experiment* experiment, SceneEditor& scene, const fs::path& active,
    const ContentBrowserPanel& browser, bool& visible, std::optional<EditorAction>& action) {
    if (!visible)
        return;
    if (ImGui::Begin("Outliner", nullptr)) {
        if (scene.document) {
            if (!ImGui::BeginTabBar("##outliner-tabs")) {
                ImGui::End();
                return;
            }
            if (ImGui::BeginTabItem("Hierarchy")) {
                hierarchy_.draw(scene);
                ImGui::EndTabItem();
            }
            if (!ImGui::BeginTabItem("Pipeline")) {
                ImGui::EndTabBar();
                ImGui::End();
                return;
            }
        }
        ImGui::TextWrapped("%s", title.c_str());
        if (ImGui::TreeNodeEx("Experiments", ImGuiTreeNodeFlags_DefaultOpen)) {
            for (const auto& relative : browser.experiments()) {
                const auto path = browser.root() / relative;
                const auto label = relative.has_parent_path() ? relative.parent_path().filename() :
                    browser.root().filename();
                const auto key = pathText(relative);
                ImGui::PushID(key.c_str());
                if (ImGui::Selectable(pathText(isScenePath(path) ? path.filename() : label).c_str(), path == active, ImGuiSelectableFlags_AllowDoubleClick) &&
                    ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    action = EditorAction{EditorActionKind::loadExperiment, path};
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                    ImGui::SetTooltip("%s", key.c_str());
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        if (experiment) {
            if (ImGui::TreeNodeEx("Active Passes", ImGuiTreeNodeFlags_DefaultOpen)) {
                for (const auto& pass : experiment->passes)
                    if (ImGui::Selectable(pass->name.c_str(), pass_ == pass->name))
                        pass_ = pass_ == pass->name ? "" : pass->name;
                ImGui::TreePop();
            }
            if (ImGui::TreeNodeEx("Resources", ImGuiTreeNodeFlags_DefaultOpen)) {
                const auto& resources = experiment->resources();
                for (const auto& [name, image] : resources.images)
                    ImGui::BulletText("%s%s", name.c_str(), image.pingPong ? " (ping-pong)" : "");
                for (const auto& [name, texture] : resources.textures)
                    ImGui::BulletText("%s (%ux%u)", name.c_str(), texture->extent.width, texture->extent.height);
                for (const auto& [name, buffer] : resources.buffers)
                    ImGui::BulletText("%s (%u elements)", name.c_str(), buffer.count);
                ImGui::TreePop();
            }
        }
        if (scene.document) {
            ImGui::EndTabItem();
            ImGui::EndTabBar();
        }
    }
    ImGui::End();
}

void InspectorPanel::inspectFile(const fs::path& root, const fs::path& selection) {
    if (selection.empty())
        return;
    ImGui::SeparatorText("Selected Asset");
    editorTheme::Typeface mono(editorTheme::Font::mono);
    ImGui::TextWrapped("%s", pathText(selection).c_str());
    std::error_code error;
    const auto resolved = AssetOps::resolve(root, selection);
    if (!resolved || !fs::exists(resolved.path, error)) {
        ImGui::TextDisabled("The selection is no longer available.");
        return;
    }
    if (fs::is_directory(resolved.path, error)) {
        ImGui::TextDisabled("Folder");
        return;
    }
    const auto bytes = fs::file_size(resolved.path, error);
    if (!error)
        ImGui::TextDisabled("%ju bytes", static_cast<std::uintmax_t>(bytes));
    if (!textFile(selection))
        return;
    const auto modified = fs::last_write_time(resolved.path, error);
    if (error)
        return;
    constexpr std::size_t maxPreview = 12 * 1024;
    if (previewPath_ != resolved.path || previewTime_ != modified) {
        std::ifstream file(resolved.path, std::ios::binary);
        preview_.resize(maxPreview + 1);
        file.read(preview_.data(), static_cast<std::streamsize>(maxPreview));
        preview_.resize(static_cast<std::size_t>(file.gcount()) + 1);
        preview_.back() = '\0';
        previewPath_ = resolved.path;
        previewTime_ = modified;
    }
    if (bytes > maxPreview)
        ImGui::TextDisabled("Preview limited to 12 KiB");
    ImGui::InputTextMultiline("##preview", preview_.data(), preview_.size(), {-FLT_MIN, 140},
        ImGuiInputTextFlags_ReadOnly);
}

void InspectorPanel::draw(Experiment* experiment, const ContentBrowserPanel& browser, SceneEditor& scene, bool& visible) {
    if (!visible) {
        scene.history().cancelPreview(PreviewSource::inspector);
        return;
    }
    if (ImGui::Begin("Inspector", nullptr)) {
        scene.pbrInspector = experiment && experiment->graph().resources.contains("environment_cube");
        if (scene.document && scene.document->scene.contains(scene.selected)) {
            if (experiment) assetDrop(scene,*experiment,false);
            inspectEntity(scene);
        } else {
            inspectFile(browser.root(), browser.selected());
        }
        if (scene.pbrInspector && scene.document && !scene.document->scene.contains(scene.selected))
            widgets::renderSettings(scene);
        scene.historyShortcuts();
        if (!scene.error.empty())
            ImGui::TextWrapped("%s", scene.error.c_str());
        if (experiment && (!scene.document || scene.selected.empty() || !pass_.empty())) {
            widgets::experimentControls(scene,*experiment,pass_.c_str());
        }
    } else {
        scene.history().cancelPreview(PreviewSource::inspector);
    }
    ImGui::End();
}
}
