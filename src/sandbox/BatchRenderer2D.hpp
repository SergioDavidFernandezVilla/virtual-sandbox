#pragma once
#include "scene/Scene.hpp"
#include <span>

namespace vsb {
struct alignas(16) Instance2D {
    glm::vec4 originSize;
    glm::vec4 axes;
    glm::vec4 color;
    glm::vec4 uv;
    glm::vec4 form;
};
static_assert(sizeof(Instance2D) == 80 && offsetof(Instance2D, axes) == 16 &&
              offsetof(Instance2D, color) == 32 && offsetof(Instance2D, uv) == 48 &&
              offsetof(Instance2D, form) == 64);

enum class Material2D { solid, texture, heatmap };
struct Sprite2DItem { Sprite2DComponent sprite; glm::mat4 world; };
struct Draw2D {
    std::uint32_t first, count;
    std::string texture;
    Material2D material;
};
struct Batch2D {
    std::vector<Instance2D> instances;
    std::vector<Draw2D> draws;
};

std::vector<Sprite2DItem> collectSprites2D(Scene& scene);
std::vector<Batch2D> packSprites2D(std::span<const Sprite2DItem> sprites, std::uint32_t capacity);
}
