#pragma once
#include "scene/SceneSerializer.hpp"
#include <memory>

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

    void historyShortcuts();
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
