#include "sandbox/CameraControls.hpp"
#include <imgui.h>

namespace vsb {
void cameraControls(Camera& camera, float delta, bool keyboard, bool hover, bool orbit, bool pan, bool freeLook,
                    bool resetShortcut) {
    const auto& io = ImGui::GetIO();
    if (keyboard && !freeLook && ImGui::Shortcut(ImGuiKey_C))
        camera.setMode(camera.mode() == CameraMode::orbit ? CameraMode::free : CameraMode::orbit);
    if (keyboard && !freeLook && resetShortcut && ImGui::Shortcut(ImGuiKey_R))
        camera.reset();

    const auto mouse = io.MouseDelta;
    if (camera.mode() == CameraMode::orbit) {
        if (pan)
            camera.pan(mouse.x, mouse.y);
        else if (orbit)
            camera.rotate(-mouse.x, -mouse.y);
        if (hover && io.MouseWheel)
            camera.zoom(io.MouseWheel);
    } else if (freeLook) {
        camera.rotate(mouse.x, mouse.y);
        if (!keyboard || io.KeyCtrl || io.KeyAlt || io.KeySuper)
            return;
        const auto axis = [](ImGuiKey positive, ImGuiKey negative) {
            return static_cast<float>(ImGui::IsKeyDown(positive)) - static_cast<float>(ImGui::IsKeyDown(negative));
        };
        camera.move({axis(ImGuiKey_D, ImGuiKey_A), axis(ImGuiKey_E, ImGuiKey_Q),
                     axis(ImGuiKey_W, ImGuiKey_S)}, delta, io.KeyShift);
    }
}
}
