#include "scene/SceneOps.hpp"
#include "scene/Scene.hpp"
#include <unordered_set>
#include <unordered_map>

namespace vsb {
BatchCommand duplicateSubtree(const Scene& scene, const std::string& root) {
    std::unordered_map<std::string, std::string> ids;
    std::unordered_set<std::string> reserved;
    BatchCommand batch;
    for (const auto& id : scene.orderedIds(root)) {
        auto entity = scene.entity(id);
        auto copyId = id + "_copy";
        for (unsigned suffix = 2; scene.contains(copyId) || !reserved.insert(copyId).second; ++suffix)
            copyId = id + "_copy_" + std::to_string(suffix);
        ids[id] = copyId;
        entity.identity.id = copyId;
        if (id == root)
            entity.identity.name += " Copy";
        else
            entity.parent = ids.at(entity.parent);
        batch.emplace_back(CreateEntity{std::move(entity)});
    }
    return batch;
}
}
