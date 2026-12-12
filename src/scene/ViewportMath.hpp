#pragma once
#include "scene/Scene.hpp"

namespace vsb {
// Call after updating the scene's world transforms.
inline glm::mat4 parentLocal(const Scene& scene, const std::string& parent, const glm::mat4& world) {
    return parent.empty() ? world : scene.world(parent).inv_world_matrix * world;
}

struct SpriteBounds {
    glm::vec2 center, size, x, y;
    float segment;
};
inline auto spriteOrder(const Sprite2DComponent& sprite) {
    return std::pair{sprite.layer, sprite.zOrder};
}
SpriteBounds spriteBounds(const Sprite2DComponent& sprite, const glm::mat4& world);
std::string pickSprite(Scene& scene, glm::vec2 point);
glm::vec2 worldPoint(const Camera2D& camera, glm::vec2 extent, glm::vec2 uv);
void zoomAt(Camera2D& camera, glm::vec2 extent, glm::vec2 uv, float wheel);
inline bool pastThreshold(glm::vec2 delta, glm::vec2 scale) {
    return glm::length(delta * scale) >= 4.f;
}
}
