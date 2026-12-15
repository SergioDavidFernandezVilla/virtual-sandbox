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
    std::optional<PbrMaterial> material = {};
};
struct SetSprite2D { std::string id; std::optional<Sprite2DComponent> value; };
struct LightEdit {
    std::optional<LightComponent::Type> type;
    std::optional<glm::vec3> color;
    std::optional<float> intensity, range;
    std::optional<bool> castsShadow = {};
    std::optional<float> shadowBias = {}, normalBias = {};
};
struct SetNeural { std::string id; std::optional<NeuralSdfComponent> value; };
struct SetMesh { std::string id; std::optional<MeshEdit> value; };
struct SetLight { std::string id; std::optional<LightEdit> value; };

using SceneOp = std::variant<CreateEntity, DeleteEntity, ReparentEntity, SetTransform, SetMetadata, SetMesh, SetLight, SetSprite2D, SetNeural>;
using BatchCommand = std::vector<SceneOp>;
class Scene;
BatchCommand duplicateSubtree(const Scene& scene, const std::string& root);
}
