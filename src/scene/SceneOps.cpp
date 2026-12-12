#include "scene/SceneOps.hpp"
#include "core/PathText.hpp"
#include <cmath>
#include <stdexcept>
#include "scene/Scene.hpp"
#include <unordered_set>
#include <unordered_map>

namespace vsb {
void validateRenderSettings(const RenderSettings& value) {
    const auto nonnegative = [](float x) { return std::isfinite(x) && x >= 0; };
    if (!nonnegative(value.environmentIntensity) || !nonnegative(value.exposure) ||
        !nonnegative(value.bloomThreshold) || !nonnegative(value.bloomIntensity) ||
        !nonnegative(value.bloomKnee) || value.bloomKnee > 1)
        throw std::invalid_argument("Invalid environment or post-processing controls");
    if (!value.hdr.empty() && (pathFromText(value.hdr).has_root_path() || pathFromText(value.hdr).extension() != ".hdr"))
        throw std::invalid_argument("Environment requires a scene-relative .hdr file");
}

void validatePbrMaterial(const PbrMaterial& material) {
    const auto unit = [](float x) { return x >= 0 && x <= 1; };
    if (material.baseColor)
        for (int i = 0; i < 4; ++i)
            if (!unit((*material.baseColor)[i]))
                throw std::invalid_argument("PBR base color must be in [0, 1]");
    if ((material.metallic && !unit(*material.metallic)) || (material.roughness && !unit(*material.roughness)))
        throw std::invalid_argument("PBR metallic and roughness must be in [0, 1]");
    if (material.emissive)
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite((*material.emissive)[i]) || (*material.emissive)[i] < 0)
                throw std::invalid_argument("PBR emission must be finite and nonnegative");
}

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
