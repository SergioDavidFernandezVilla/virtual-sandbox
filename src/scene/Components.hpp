#pragma once
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <vector>

namespace vsb {
struct IdComponent {
    std::string id;
    std::string name;
    bool operator==(const IdComponent&) const = default;
};

struct HierarchyComponent {
    std::string parent_id;
    std::vector<std::string> children_ids;
};

struct TransformComponent {
    glm::vec3 position{0};
    glm::vec3 rotation_deg{0};
    glm::vec3 scale{1};
    bool operator==(const TransformComponent&) const = default;
};

struct WorldTransformComponent {
    glm::mat4 world_matrix{1};
    glm::mat4 inv_world_matrix{1};
    bool dirty{true};
};

struct MeshComponent {
    std::string mesh;
    glm::vec4 base_color{1};
    bool visible{true};
    bool operator==(const MeshComponent&) const = default;
};

struct LightComponent {
    enum Type { Directional, Point } type = Directional;
    glm::vec3 color{1};
    float intensity = 1.0f;
    float range = 10.0f;
    bool operator==(const LightComponent&) const = default;
};

struct SceneEntity {
    IdComponent identity;
    std::string parent;
    TransformComponent transform;
    std::optional<MeshComponent> mesh;
    std::optional<LightComponent> light;
    bool operator==(const SceneEntity&) const = default;
};

struct SceneBounds {
    glm::vec3 min{-0.5f};
    glm::vec3 max{0.5f};
};

glm::mat4 localMatrix(const TransformComponent& transform);
std::optional<TransformComponent> decomposeTransform(const glm::mat4& matrix, bool exact = true);
}
