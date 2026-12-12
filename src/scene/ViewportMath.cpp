#include "scene/ViewportMath.hpp"
#include <cmath>

namespace vsb {
SpriteBounds spriteBounds(const Sprite2DComponent& sprite, const glm::mat4& world) {
    auto center = glm::vec2(world[3]);
    auto size = sprite.size;
    auto x = glm::vec2(world[0]);
    auto y = glm::vec2(world[1]);
    float segment = 0;
    if (sprite.kind == Shape2D::line) {
        segment = std::hypot(sprite.end.x, sprite.end.y);
        if (segment > 0.0f) {
            const auto dir = sprite.end / segment;
            center += (x * sprite.end.x + y * sprite.end.y) * 0.5f;
            const auto tangent = x * dir.x + y * dir.y;
            y = -x * dir.y + y * dir.x;
            x = tangent;
        }
        size = {segment + sprite.thickness, sprite.thickness};
    }
    return {center, size, x, y, segment};
}

std::string pickSprite(Scene& scene, glm::vec2 point) {
    scene.update_world_transforms();
    std::string hit;
    std::pair<int, int> best{};
    // Same traversal as collectSprites2D. Equal stable-sort keys draw last on top.
    for (const auto& id : scene.orderedIds()) {
        const auto sprite = scene.entity(id).sprite2D;
        if (!sprite || !sprite->visible || (!hit.empty() && spriteOrder(*sprite) < best))
            continue;
        const auto b = spriteBounds(*sprite, scene.world(id).world_matrix);
        const glm::mat2 axes{b.x, b.y};
        if (std::abs(glm::determinant(axes)) <= 1e-7f * glm::length(b.x) * glm::length(b.y))
            continue;
        const auto local = glm::inverse(axes) * (point - b.center);
        if (glm::all(glm::lessThanEqual(glm::abs(local), b.size * .5f))) {
            hit = id;
            best = spriteOrder(*sprite);
        }
    }
    return hit;
}

glm::vec2 worldPoint(const Camera2D& camera, glm::vec2 extent, glm::vec2 uv) {
    return camera.pos + (uv - .5f) * glm::vec2{1,-1} * extent / camera.zoom;
}

void zoomAt(Camera2D& camera, glm::vec2 extent, glm::vec2 uv, float wheel) {
    const auto anchor = worldPoint(camera, extent, uv);
    camera.zoom = glm::clamp(camera.zoom * std::pow(1.15f, wheel), .001f, 10000.f);
    camera.pos += anchor - worldPoint(camera, extent, uv);
}
}
