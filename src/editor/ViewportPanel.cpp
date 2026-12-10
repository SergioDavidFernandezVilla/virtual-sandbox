#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/CameraControls.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vsb {
namespace {
void nextControl(float width) {
    if (ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <
        ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x)
        ImGui::SameLine();
}

bool button(const char* label) {
    nextControl(ImGui::CalcTextSize(label).x + 2 * ImGui::GetStyle().FramePadding.x);
    return ImGui::Button(label);
}

void toolbar(Experiment& experiment, ViewportState& state, std::optional<EditorAction>& action, float delta) {
    if (ImGui::Button(state.playing ? "Pause" : "Play")) {
        state.playing = !state.playing;
        state.step = false;
    }
    ImGui::BeginDisabled(state.playing);
    if (button("Step +1"))
        state.step = true;
    ImGui::EndDisabled();
    if (button("Reset Sim"))
        experiment.resetSimulation();
    if (button("Reload (F5)"))
        action = EditorAction{EditorActionKind::reload};
    nextControl(76);
    ImGui::SetNextItemWidth(76);
    int mode = experiment.camera.mode() == CameraMode::orbit ? 0 : 1;
    if (ImGui::Combo("##camera-mode", &mode, "Orbit\0Free\0"))
        experiment.camera.setMode(mode == 0 ? CameraMode::orbit : CameraMode::free);
    if (button("Reset Cam"))
        experiment.camera.reset();
    if (button("Capture PNG"))
        action = EditorAction{EditorActionKind::capture};
    const auto extent = experiment.draw.extent;
    char stats[96];
    std::snprintf(stats, sizeof(stats), "%ux%u  |  %.0f FPS  |  %.2f ms GPU", extent.width,
        extent.height, delta > 0.0f ? 1.0f / delta : 0.0f, experiment.profiler.last().total);
    nextControl(ImGui::CalcTextSize(stats).x);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", stats);
}
}

void ViewportPanel::draw(Experiment* experiment, std::uint64_t texture, float delta, bool& visible,
                         ViewportState& state, std::optional<EditorAction>& action, SceneEditor& editor) {
    state.renderedImage = false;
    if (!visible) {
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
        return;
    }
    if (ImGui::Begin("Viewport", &visible, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (!experiment) {
            ImGui::TextDisabled("Open an experiment to render it here.");
        } else {
            toolbar(*experiment, state, action, delta);
            if (editor.document) {
                sceneShortcuts(editor);
                sceneToolbar(editor);
            }
            const auto available = ImGui::GetContentRegionAvail();
            const ImVec2 area{std::max(available.x, 1.0f), std::max(available.y, 1.0f)};
            const auto scale = ImGui::GetIO().DisplayFramebufferScale;
            const std::array measured{static_cast<std::uint32_t>(std::max(64.0f, std::round(area.x * scale.x))),
                static_cast<std::uint32_t>(std::max(64.0f, std::round(area.y * scale.y)))};
            const auto now = std::chrono::steady_clock::now();
            if (candidate_ != measured) {
                candidate_ = measured;
                changed_ = now;
                sizeSent_ = false;
            }
            if (!sizeSent_ && (now - changed_ >= std::chrono::milliseconds(150) ||
                              ImGui::IsMouseReleased(ImGuiMouseButton_Left))) {
                state.resize = candidate_;
                sizeSent_ = true;
            }

            const auto extent = experiment->draw.extent;
            const auto fit = std::min(area.x / static_cast<float>(extent.width),
                                      area.y / static_cast<float>(extent.height));
            const ImVec2 image{fit * static_cast<float>(extent.width), fit * static_cast<float>(extent.height)};
            const auto origin = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(origin, {origin.x + area.x, origin.y + area.y},
                ImGui::GetColorU32(ImGuiCol_DockingEmptyBg), 3.0f);
            ImGui::SetCursorScreenPos({origin.x + (area.x - image.x) * 0.5f,
                                       origin.y + (area.y - image.y) * 0.5f});
            const auto imageOrigin = ImGui::GetCursorScreenPos();
            ImGui::Image(texture, image);
            state.renderedImage = true;
            const auto& io = ImGui::GetIO();
            const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(
                imageOrigin, {imageOrigin.x + image.x, imageOrigin.y + image.y});
            const bool blocked = editor.document &&
                gizmo(editor, *experiment, {imageOrigin.x, imageOrigin.y, image.x, image.y});
            for (int i = 0; i != 3; ++i) {
                if (!ImGui::IsMouseDown(i))
                    dragging_[i] = false;
                else if (hovered && !blocked && ImGui::IsMouseClicked(i))
                    dragging_[i] = true;
            }
            if (editor.document) {
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    picking_ = hovered && !blocked && !io.KeyShift;
                    orbiting_ = false;
                }
                if (blocked || ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                    picking_ = false;
                    orbiting_ = !blocked;
                }
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                    if (picking_ && hovered && !blocked) {
                        const glm::vec2 uv{(io.MousePos.x - imageOrigin.x) / image.x,
                                           (io.MousePos.y - imageOrigin.y) / image.y};
                        const auto ray = experiment->camera.screen_to_ray(uv, image.x / image.y);
                        editor.select(editor.document->scene.pick_entity(ray.origin, ray.direction).value_or(""));
                    }
                    picking_ = false;
                }
            }
            const bool left = dragging_[0] && (!editor.document || orbiting_ || io.KeyShift);
            if (!blocked)
                cameraControls(experiment->camera, delta, hovered && !io.WantTextInput,
                    hovered, left, dragging_[1], dragging_[2], !editor.document);
            else
                std::ranges::fill(dragging_, false);
        }
    } else {
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
    }
    ImGui::End();
}
}
