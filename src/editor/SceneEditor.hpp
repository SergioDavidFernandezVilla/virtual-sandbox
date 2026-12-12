#pragma once
#include "scene/SceneSerializer.hpp"
#include <imgui.h>

namespace vsb {
struct AssetListing;
struct ThumbnailSource;
class SandboxRuntime;
struct SceneEditor {
    SandboxRuntime* runtime = nullptr;
    std::shared_ptr<SceneDocument> standalone;
    std::uint64_t generation = 0;
    CommandBus& history() { return document ? document->commands : standalone->commands; }
    ThumbnailSource* previews = nullptr;
    std::shared_ptr<const AssetListing> assets;
    std::filesystem::path assetRoot;
    SceneDocument* document = nullptr;
    std::filesystem::path projectRoot;
    std::string selected;
    bool pbrInspector = false;
    std::string error;
    bool temporary = false, view2D = false, blocked = false;
    int operation = 1;
    void sceneShortcuts();

    void select(std::string id) {
        if (selected != id) {
            document->commands.cancelPreview();
            selected = std::move(id);
        }
    }

    void historyShortcuts() {
        const auto& io = ImGui::GetIO();
        if (!ImGui::IsWindowFocused() || io.WantTextInput || io.AppFocusLost || ImGui::IsAnyItemActive() ||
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
            action(history());
            error.clear();
        } catch (const std::exception& failure) {
            error = failure.what();
        }
    }
};
}
