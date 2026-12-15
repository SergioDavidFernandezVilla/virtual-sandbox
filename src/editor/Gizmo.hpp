#pragma once
#include "core/Camera.hpp"
#include "scene/ViewportMath.hpp"
#include <array>

namespace vsb {
struct HandleVertex {
    glm::vec2 ndc;
    glm::vec4 tint;
};
enum class Tool { select, move, rotate, scale };
enum class Gesture { idle, pending, camera, handle, hud };
struct Gizmo {
    Tool tool = Tool::select;
    bool local = true, flat = false;
    glm::vec2 extent{1}, size{1};
    Camera camera{CameraConfig{}};
    Camera2D ortho;
    glm::mat4 world{1}, vp{1};
    glm::mat3 basis{1};
    TransformComponent initial;
    float radius{};
    glm::vec2 project(glm::vec3 point) const;
    CameraRay ray(glm::vec2 pixel) const;
    void setup(const Camera&, Camera2D, glm::vec2 resolution, glm::vec2 display, bool twoD);
    void pivot(const glm::mat4&, TransformComponent);
    std::optional<TransformComponent> transform(int handle, glm::vec2 start, glm::vec2 current,
                                                const glm::mat4& inverseParent) const;
};
struct Interaction {
    Gesture gesture = Gesture::idle;
    int handle = -1;
    glm::vec2 start{}, last{};
    bool pan{};
    void press(glm::vec2 point, int hit, bool navigate, bool locked);
    void motion(glm::vec2 point);
};
struct Guides {
    std::vector<HandleVertex> vertices;
    glm::mat4 vp{1}, world{1};
    std::string mesh, neural;
    bool flat = false;
    int build(const Gizmo&, glm::vec2 pointer, int active, const Sprite2DComponent* sprite = nullptr);
};
} // namespace vsb
