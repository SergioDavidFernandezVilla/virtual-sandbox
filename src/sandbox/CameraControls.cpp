#include "sandbox/CameraControls.hpp"
#include <imgui.h>

namespace vsb {
void cameraControls(Camera& camera, float delta, bool shortcuts, bool hover, bool left, bool middle, bool right, bool resetShortcut) {
    const auto& io = ImGui::GetIO();
    if (shortcuts && ImGui::IsKeyPressed(ImGuiKey_C, false))
        camera.setMode(camera.mode() == CameraMode::orbit ? CameraMode::free : CameraMode::orbit);
    if (shortcuts && resetShortcut && !io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false))
        camera.reset();

    const auto mouse = io.MouseDelta;
    if (camera.mode() == CameraMode::orbit) {
        if (middle || (left && io.KeyShift))
            camera.pan(mouse.x, mouse.y);
        else if (left)
            camera.rotate(-mouse.x, -mouse.y);
        if (hover && io.MouseWheel)
            camera.zoom(io.MouseWheel);
    } else if (right) {
        camera.rotate(mouse.x, mouse.y);
        const auto axis = [](ImGuiKey positive, ImGuiKey negative) {
            return static_cast<float>(ImGui::IsKeyDown(positive)) - static_cast<float>(ImGui::IsKeyDown(negative));
        };
        camera.move({axis(ImGuiKey_D, ImGuiKey_A), axis(ImGuiKey_E, ImGuiKey_Q),
                     axis(ImGuiKey_W, ImGuiKey_S)}, delta, io.KeyShift);
    }
}
}
