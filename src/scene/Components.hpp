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

struct PbrMaterial {
    std::optional<glm::vec4> baseColor;
    std::optional<float> metallic, roughness;
    std::optional<glm::vec3> emissive;
    bool operator==(const PbrMaterial&) const = default;
};

struct RenderSettings {
    std::string hdr;
    float environmentIntensity = 1.0f;
    float exposure = 1.0f;
    float bloomThreshold = 1.0f;
    float bloomKnee = 0.5f;
    float bloomIntensity = 0.12f;
    bool operator==(const RenderSettings&) const = default;
};

void validateRenderSettings(const RenderSettings& settings);
void validatePbrMaterial(const PbrMaterial& material);

struct MeshComponent {
    std::string mesh;
    glm::vec4 base_color{1};
    bool visible{true};
    PbrMaterial material{};
    bool operator==(const MeshComponent&) const = default;
};

struct LightComponent {
    enum Type { Directional, Point } type = Directional;
    glm::vec3 color{1};
    float intensity = 1.0f;
    float range = 10.0f;
    bool castsShadow = false;
    float shadowBias = 0.001f;
    float normalBias = 0.02f;
    bool operator==(const LightComponent&) const = default;
};

enum class Shape2D { quad, roundedRect, circle, line, ring, heatmap };
inline constexpr const char* shapeNames2D[]{"quad", "rounded_rect", "circle", "line", "ring", "heatmap"};

struct Sprite2DComponent {
    Shape2D kind = Shape2D::quad;
    glm::vec2 size{1};
    glm::vec4 color{1};
    glm::vec4 uv{0, 0, 1, 1};
    std::string texture;
    int layer = 0, zOrder = 0;
    bool visible = true;
    float radius = 0.25f, thickness = 1.0f;
    glm::vec2 end{1, 0};
    std::string textureFile;
    std::string binding() const { return textureFile.empty() ? texture : "@file:" + textureFile; }
    bool operator==(const Sprite2DComponent&) const = default;
};

struct Camera2D {
    glm::vec2 pos{0};
    float zoom = 1.0f;
    bool operator==(const Camera2D&) const = default;
};

struct NeuralSdfComponent {
    std::string model;
    int maxSteps = 64;
    float epsilon = .003f, relaxation = .75f;
    bool shadows = true, visible = true;
    float ao = 1;
    PbrMaterial material{};
    bool operator==(const NeuralSdfComponent&) const = default;
};

struct SceneEntity {
    IdComponent identity;
    std::string parent;
    TransformComponent transform;
    std::optional<MeshComponent> mesh;
    std::optional<LightComponent> light;
    std::optional<Sprite2DComponent> sprite2D{};
    std::optional<NeuralSdfComponent> neural{};
    bool operator==(const SceneEntity&) const = default;
};

struct SceneBounds {
    glm::vec3 min{-0.5f};
    glm::vec3 max{0.5f};
};

glm::mat4 localMatrix(const TransformComponent& transform);
std::optional<TransformComponent> decomposeTransform(const glm::mat4& matrix, bool exact = true);
}
