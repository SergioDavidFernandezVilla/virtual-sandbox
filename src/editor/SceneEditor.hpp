#pragma once
#include "scene/SceneSerializer.hpp"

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
