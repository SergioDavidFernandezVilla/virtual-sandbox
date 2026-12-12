#include "editor/AssetsPanel.hpp"
#include "editor/InspectorPanel.hpp"
#include "editor/EditorWidgets.hpp"
#include "core/PathText.hpp"
#include "editor/ContentBrowserPanel.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <cstring>
#include <fstream>
#include <glm/gtc/type_ptr.hpp>

namespace vsb {
namespace fs = std::filesystem;
namespace {
template<class T, class Widget>
void edit(std::byte* data, Widget widget) {
    T value{};
    std::memcpy(&value, data, sizeof(value));
    if (widget(value))
        std::memcpy(data, &value, sizeof(value));
}

void drawControl(ExperimentPass& pass, const ParamMember& member) {
    auto* data = pass.paramData(member);
    const auto* label = member.name.c_str();
    switch (member.kind) {
    case ParamKind::boolean:
        edit<std::uint32_t>(data, [label](std::uint32_t& value) {
            bool checked = value != 0;
            const bool changed = ImGui::Checkbox(label, &checked);
            value = checked;
            return changed;
        });
        break;
    case ParamKind::integer:
        edit<std::int32_t>(data, [label](auto& value) { return ImGui::InputScalar(label, ImGuiDataType_S32, &value); });
        break;
    case ParamKind::unsignedInteger:
        edit<std::uint32_t>(data, [label](auto& value) { return ImGui::InputScalar(label, ImGuiDataType_U32, &value); });
        break;
    case ParamKind::floating:
        edit<float>(data, [label](float& value) { return ImGui::DragFloat(label, &value, 0.01f); });
        break;
    default: {
        std::array<float, 4> values{};
        std::memcpy(values.data(), data, member.size);
        if (ImGui::DragScalarN(label, ImGuiDataType_Float, values.data(),
                static_cast<int>(member.size / sizeof(float)), 0.01f))
            std::memcpy(data, values.data(), member.size);
        break;
    }
    }
}

void cameraControlsPanel(Camera& camera, std::string& error) {
    auto config = camera.state();
    bool changed = ImGui::DragFloat3("Position", glm::value_ptr(config.position), 0.05f);
    changed |= ImGui::DragFloat3("Target", glm::value_ptr(config.target), 0.05f);
    changed |= ImGui::SliderFloat("FOV", &config.fovDegrees, 1.0f, 175.0f, "%.1f deg");
    if (changed) {
        try {
            camera.update(config);
            error.clear();
        } catch (const std::exception& failure) {
            error = failure.what();
        }
    }
    if (ImGui::SmallButton("Reset Camera")) {
        camera.reset();
        error.clear();
    }
    if (!error.empty())
        ImGui::TextWrapped("%s", error.c_str());
}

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
    if (ImGui::Begin("Outliner", &visible)) {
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
        if (scene.document)
            scene.document->commands.cancelPreview(PreviewSource::inspector);
        return;
    }
    if (ImGui::Begin("Inspector", &visible)) {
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
            ImGui::SeparatorText("Camera");
            cameraControlsPanel(experiment->camera, error_);
            ImGui::SeparatorText("Parameters");
            bool reflected = false;
            for (auto& pass : experiment->passes) {
                if (pass->layout.members.empty())
                    continue;
                reflected = true;
                if (pass->name == pass_)
                    ImGui::SetNextItemOpen(true, ImGuiCond_Always);
                if (ImGui::TreeNode(pass->name.c_str())) {
                    for (const auto& member : pass->layout.members) {
                        drawControl(*pass, member);
                        if (ImGui::IsItemEdited())
                            experiment->invalidate();
                    }
                    ImGui::TreePop();
                }
            }
            if (!reflected)
                ImGui::TextDisabled("This experiment has no reflected parameters.");
        }
    } else if (scene.document) {
        scene.document->commands.cancelPreview(PreviewSource::inspector);
    }
    ImGui::End();
}
}
