#include "editor/AssetsPanel.hpp"
#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "scene/ViewportMath.hpp"
#include "rhi/ImGuiLayer.hpp"
#include "sandbox/CameraControls.hpp"
#include "sandbox/Experiment.hpp"
#include <imgui.h>
#include <ImGuizmo.h>
#include <algorithm>
#include <cmath>

namespace vsb {
namespace {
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
        editor.blocked = true;
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
        return;
    }

    // WantCaptureMouse includes the viewport window itself. Use the actual item owner.
    const bool canStart = hovered && !ImGui::IsAnyItemActive() && !io.WantTextInput;
    const glm::vec2 mouse{io.MousePos.x, io.MousePos.y};
    const glm::vec2 size{rect.width, rect.height};
    const glm::vec2 extent{experiment.draw.extent.width, experiment.draw.extent.height};
    const auto uv = (mouse - glm::vec2{rect.x, rect.y}) / size;
    const bool idle = gesture_ == Gesture::none && !hadGizmoPreview_ && !ImGuizmo::IsUsingAny();
    if (overlay(experiment, editor, rect, canStart && idle)) {
        editor.blocked = true;
        return;
    }
    if (editor.document && gizmo(editor, experiment, rect, canStart && gesture_ == Gesture::none)) {
        editor.blocked = true;
        clearGesture();
        return;
    }

    const bool free = !editor.view2D && experiment.camera.mode() == CameraMode::free;
    if (gesture_ == Gesture::none && canStart) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && (!free || (editor.document && !io.KeyShift))) {
            press_ = mouse;
            gestureButton_ = ImGuiMouseButton_Left;
            if (io.KeyShift)
                gesture_ = Gesture::pan;
            else
                gesture_ = editor.document ? Gesture::pick : editor.view2D ? Gesture::pan : Gesture::orbit;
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
        if (pastThreshold(mouse - press_, {io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y}))
            gesture_ = free ? Gesture::none : editor.view2D ? Gesture::pan : Gesture::orbit;
        if (gesture_ == Gesture::pick && ImGui::IsMouseReleased(ImGuiMouseButton_Left) && canStart) {
            auto& scene = editor.document->scene;
            if (editor.view2D) {
                editor.select(pickSprite(scene, worldPoint(experiment.view2D, extent, uv)));
            } else {
                const auto ray = experiment.camera.screen_to_ray(uv, extent.x / extent.y);
                editor.select(scene.pick_entity(ray.origin, ray.direction).value_or(""));
            }
        }
    }
    if (gestureButton_ >= 0 && !ImGui::IsMouseDown(gestureButton_))
        clearGesture();
    const bool keyboard = !io.WantTextInput && !ImGui::IsAnyItemActive() && ImGui::IsWindowFocused() &&
                          (hovered || gesture_ == Gesture::free);
    if (editor.view2D) {
        auto& camera = experiment.view2D;
        if (gesture_ == Gesture::pan)
            camera.pos -= glm::vec2{io.MouseDelta.x, -io.MouseDelta.y} * extent / size / camera.zoom;
        if (canStart && io.MouseWheel)
            zoomAt(camera, extent, uv, io.MouseWheel);
        return;
    }
    cameraControls(experiment.camera, delta, keyboard, canStart, gesture_ == Gesture::orbit,
                   gesture_ == Gesture::pan, gesture_ == Gesture::free, !editor.document);
}

void ViewportPanel::draw(Experiment* experiment, std::uint64_t texture, float delta, bool& visible,
                         ViewportState& state, std::optional<EditorAction>& action, SceneEditor& editor) {
    state.renderedImage = false;
    editor.blocked = false;
    const auto suspend = [&] {
        state.resize.reset();
        candidate_ = {};
        if (editor.document)
            editor.document->commands.cancelPreview(PreviewSource::gizmo);
        resetSceneInput();
    };
    if (!visible) {
        suspend();
        return;
    }
    if (ImGui::Begin("Viewport", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        if (!experiment) {
            ImGui::TextDisabled("Open an experiment to render it here.");
            suspend();
        } else {
            state.target.refresh(experiment->graph());
            std::erase_if(state.target.choices, [&](const auto& id) { return !experiment->target(id).inspectable; });
            if (!experiment->target(state.target.name).inspectable)
                state.target.name = "final";
            const bool retry = toolbar(*experiment, editor, state, action, delta);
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
                state.resize.reset();
                candidate_ = measured;
                changed_ = now;
                sizeSent_ = false;
            }
            if (!sizeSent_ && (now - changed_ >= std::chrono::milliseconds(150) ||
                              ImGui::IsMouseReleased(ImGuiMouseButton_Left))) {
                state.resize = candidate_;
                sizeSent_ = true;
            }

            const auto extent = experiment->target(state.target.name).extent;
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
            ImGuiLayer::drawViewportImage(texture, image);
            state.renderedImage = true;
            const auto min = ImGui::GetItemRectMin();
            const auto size = ImGui::GetItemRectSize();
            if (state.target.name == "final" && !assetDrop(editor,*experiment,true)) {
                imageInput(*experiment, editor, {min.x, min.y, size.x, size.y}, delta);
                if (editor.document && gesture_ == Gesture::none)
                    editor.sceneShortcuts();
            } else {
                if (editor.document)
                    editor.document->commands.cancelPreview(PreviewSource::gizmo);
                resetSceneInput();
            }
        }
    } else {
        suspend();
    }
    ImGui::End();
}
}
