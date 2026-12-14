#pragma once
#include "scene/SceneSerializer.hpp"
#include <memory>

namespace vsb {
struct AssetListing;
class SandboxRuntime;
struct SceneEditor {
    SandboxRuntime* runtime = nullptr;
    std::shared_ptr<SceneDocument> standalone;
    std::uint64_t generation = 0;
    CommandBus& history() { return document ? document->commands : standalone->commands; }
    std::shared_ptr<const AssetListing> assets;
    std::filesystem::path assetRoot;
    SceneDocument* document = nullptr;
    std::filesystem::path projectRoot;
    std::string selected;
    std::string error;

    void select(std::string id) {
        if (selected != id) {
            document->commands.cancelPreview();
            selected = std::move(id);
        }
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
