#pragma once
#include "scene/Components.hpp"
#include <variant>

namespace vsb {
struct CreateEntity { SceneEntity value; };
struct DeleteEntity { std::string id; };
struct ReparentEntity { std::string id, parent; bool keepWorld = false; };
struct SetTransform {
    std::string id;
    std::optional<glm::vec3> position, rotation, scale;
};
struct SetMetadata { std::string id, name; };
struct MeshEdit {
    std::optional<std::string> mesh;
    std::optional<glm::vec4> color;
    std::optional<bool> visible;
};
struct LightEdit {
    std::optional<LightComponent::Type> type;
    std::optional<glm::vec3> color;
    std::optional<float> intensity, range;
};
struct SetMesh { std::string id; std::optional<MeshEdit> value; };
struct SetLight { std::string id; std::optional<LightEdit> value; };

using SceneOp = std::variant<CreateEntity, DeleteEntity, ReparentEntity, SetTransform, SetMetadata, SetMesh, SetLight>;
using BatchCommand = std::vector<SceneOp>;
}
