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

bool toolbar(Experiment& experiment, ViewportState& state, std::optional<EditorAction>& action, float delta) {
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
    const auto cameraWidth = ImGui::CalcTextSize("Orbit").x + ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x;
    nextControl(cameraWidth);
    ImGui::SetNextItemWidth(cameraWidth);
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
    constexpr auto retryLabel = "Retry resize";
    const auto retryWidth = ImGui::CalcTextSize(retryLabel).x + 2 * ImGui::GetStyle().FramePadding.x;
    nextControl(std::max(ImGui::CalcTextSize(stats).x, retryWidth));
    if (state.resizeFailed) {
        const bool retry = ImGui::Button(retryLabel);
        ImGui::SetItemTooltip("Viewport resize failed. The previous render target is still in use.");
        return retry;
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", stats);
    return false;
}

constexpr float minimumImagePixels = 16;

bool usableImage(ImVec2 area, ImVec2 scale) {
    const float width = area.x * scale.x;
    const float height = area.y * scale.y;
    return std::isfinite(width) && std::isfinite(height) &&
           width >= minimumImagePixels && height >= minimumImagePixels;
}
}

void ViewportPanel::clearGesture() {
    gesture_ = Gesture::none;
    gestureButton_ = -1;
}

void ViewportPanel::imageInput(Experiment& experiment, SceneEditor& editor, ImGuiViewportRect rect, float delta) {
    const auto& io = ImGui::GetIO();
    const bool hovered = ImGui::IsItemHovered();
    if (io.AppFocusLost || ImGui::GetDragDropPayload() ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
        return;
    }

    const bool canStart = hovered && !ImGui::IsAnyItemActive();
    if (editor.document && gizmo(editor, experiment, rect, canStart && gesture_ == Gesture::none)) {
        clearGesture();
        return;
    }

    const bool free = experiment.camera.mode() == CameraMode::free;
    if (gesture_ == Gesture::none && canStart) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (!free || (editor.document && !io.KeyShift))) {
            gestureButton_ = ImGuiMouseButton_Left;
            if (io.KeyShift)
                gesture_ = Gesture::pan;
            else
                gesture_ = editor.document ? Gesture::pick : Gesture::orbit;
        } else if (!free && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
            gestureButton_ = ImGuiMouseButton_Middle;
            gesture_ = Gesture::pan;
        } else if (free && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
            gestureButton_ = ImGuiMouseButton_Right;
            gesture_ = Gesture::free;
        }
        if (gesture_ != Gesture::none)
            ImGui::SetWindowFocus();
    }

    if (gesture_ == Gesture::pick) {
        const auto movement = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left);
        if (movement.x != 0 || movement.y != 0)
            gesture_ = free ? Gesture::none : Gesture::orbit;
        if (gesture_ == Gesture::pick && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && hovered) {
            const glm::vec2 uv{(io.MousePos.x - rect.x) / rect.width, (io.MousePos.y - rect.y) / rect.height};
            const auto ray = experiment.camera.screen_to_ray(uv, rect.width / rect.height);
            editor.select(editor.document->scene.pick_entity(ray.origin, ray.direction).value_or(""));
        }
    }
    if (gestureButton_ >= 0 && !ImGui::IsMouseDown(gestureButton_))
        clearGesture();
    const bool keyboard = !io.WantTextInput && !ImGui::IsAnyItemActive() && ImGui::IsWindowFocused() &&
                          (hovered || gesture_ == Gesture::free);
    cameraControls(experiment.camera, delta, keyboard, canStart, gesture_ == Gesture::orbit,
                   gesture_ == Gesture::pan, gesture_ == Gesture::free, !editor.document);
}

void ViewportPanel::draw(Experiment* experiment, std::uint64_t texture, float delta, bool& visible,
                         ViewportState& state, std::optional<EditorAction>& action, SceneEditor& editor) {
    state.renderedImage = false;
    state.resize.reset();
    const auto suspend = [&] {
        candidate_ = {};
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
    };
    if (!visible) {
        suspend();
        return;
    }
    if (ImGui::Begin("Viewport", &visible, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (!experiment) {
            ImGui::TextDisabled("Open an experiment to render it here.");
            suspend();
        } else {
            if (editor.document)
                sceneShortcuts(editor);
            const auto space = ImGui::GetContentRegionAvail();
            const float row = ImGui::GetFrameHeightWithSpacing();
            const bool compact = space.x < ImGui::GetFontSize() * 30 || space.y < 5 * row;
            bool retry = false;
            if (compact) {
                if (ImGui::Button(state.resizeFailed ? "Resize failed###viewport-controls" : "Controls...###viewport-controls"))
                    ImGui::OpenPopup("Viewport controls");
                if (ImGui::BeginPopup("Viewport controls")) {
                    retry = toolbar(*experiment, state, action, delta);
                    if (editor.document)
                        sceneToolbar(editor, true);
                    ImGui::EndPopup();
                }
            } else {
                retry = toolbar(*experiment, state, action, delta);
                if (editor.document)
                    sceneToolbar(editor, false);
            }
            if (retry) {
                sizeSent_ = false;
                state.resizeFailed = false;
            }
            const auto area = ImGui::GetContentRegionAvail();
            const auto scale = ImGui::GetIO().DisplayFramebufferScale;
            if (!usableImage(area, scale)) {
                suspend();
                ImGui::TextDisabled("Viewport too small");
                ImGui::End();
                return;
            }
            const std::array measured{static_cast<std::uint32_t>(std::round(area.x * scale.x)),
                static_cast<std::uint32_t>(std::round(area.y * scale.y))};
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
            if (!usableImage(image, scale)) {
                if (editor.document)
                    editor.document->commands.cancelPreview(PreviewSource::gizmo);
                resetSceneInput();
                ImGui::End();
                return;
            }
            const auto origin = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddRectFilled(origin, {origin.x + area.x, origin.y + area.y},
                ImGui::GetColorU32(ImGuiCol_DockingEmptyBg), ImGui::GetStyle().ChildRounding);
            ImGui::SetCursorScreenPos({origin.x + (area.x - image.x) * 0.5f,
                                       origin.y + (area.y - image.y) * 0.5f});
            const auto imageOrigin = ImGui::GetCursorScreenPos();
            ImGui::Image(texture, image);
            state.renderedImage = true;
            imageInput(*experiment, editor, {imageOrigin.x, imageOrigin.y, image.x, image.y}, delta);
        }
    } else {
        suspend();
    }
    ImGui::End();
}
}
