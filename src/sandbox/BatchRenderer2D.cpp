#include "sandbox/BatchRenderer2D.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include "scene/ViewportMath.hpp"

namespace vsb {
namespace {
Instance2D pack(const Sprite2DItem& item) {
    const auto& sprite = item.sprite;
    const auto [center, size, x, y, segment] = spriteBounds(sprite, item.world);
    return {{center, size.x, size.y}, {x, y.x, y.y}, sprite.color, sprite.uv,
            {static_cast<float>(sprite.kind), sprite.radius, sprite.thickness, segment}};
}
}

std::vector<Sprite2DItem> collectSprites2D(Scene& scene) {
    scene.update_world_transforms();
    std::vector<Sprite2DItem> sprites;
    for (const auto& id : scene.orderedIds()) {
        auto sprite = scene.entity(id).sprite2D;
        if (sprite && sprite->visible) {
            sprite->texture = sprite->binding();
            sprites.push_back({std::move(*sprite), scene.world(id).world_matrix});
        }
    }
    return sprites;
}

std::vector<Batch2D> packSprites2D(std::span<const Sprite2DItem> sprites, std::uint32_t capacity) {
    if (capacity == 0)
        throw std::invalid_argument("2D instance page capacity must be positive");
    std::vector<const Sprite2DItem*> ordered;
    ordered.reserve(sprites.size());
    for (const auto& item : sprites)
        if (item.sprite.visible)
            ordered.push_back(&item);
    std::stable_sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) {
        return spriteOrder(a->sprite) < spriteOrder(b->sprite);
    });
    std::vector<Batch2D> result;
    for (const auto* item : ordered) {
        if (result.empty() || result.back().instances.size() == capacity)
            result.emplace_back();
        auto& batch = result.back();
        const auto& sprite = item->sprite;
        const auto material = sprite.kind == Shape2D::heatmap ? Material2D::heatmap :
            sprite.texture.empty() ? Material2D::solid : Material2D::texture;
        if (batch.draws.empty() || batch.draws.back().texture != sprite.texture || batch.draws.back().material != material)
            batch.draws.push_back({static_cast<std::uint32_t>(batch.instances.size()), 0, sprite.texture, material});
        batch.instances.push_back(pack(*item));
        ++batch.draws.back().count;
    }
    return result;
}
}
