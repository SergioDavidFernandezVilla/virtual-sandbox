#pragma once
#include "scene/SceneSerializer.hpp"
#include <imgui.h>

namespace vsb {
struct SceneEditor {
    SceneDocument* document = nullptr;
    std::string selected;
    std::string error;

    void select(std::string id) {
        if (selected != id) {
            document->commands.cancelPreview();
            selected = std::move(id);
        }
    }

    void historyShortcuts() {
        const auto& io = ImGui::GetIO();
        if (!document || !ImGui::IsWindowFocused() || io.WantTextInput || io.AppFocusLost || ImGui::IsAnyItemActive() ||
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
            ImGui::IsMouseDown(ImGuiMouseButton_Right) ||
            ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
            return;
        const bool redo = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Y);
        const bool alternate = ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z);
        if (redo || alternate)
            edit([](CommandBus& bus) { bus.redo(); });
        if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Z))
            edit([](CommandBus& bus) { bus.undo(); });
    }

    template<class F>
    void edit(F action) {
        try {
            action(document->commands);
            error.clear();
        } catch (const std::exception& failure) {
            error = failure.what();
        }
    }
};
}
