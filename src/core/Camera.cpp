#include "core/Camera.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vsb {
namespace {
constexpr glm::vec3 up{0, 1, 0};

glm::vec3 right(glm::vec3 forward) {
    return glm::normalize(glm::cross(forward,
        std::abs(forward.y) > 0.9999f ? glm::vec3{0, 0, 1} : up));
}
}

Camera::Camera(CameraConfig config) : initial_(config), state_(config) {
    const auto distance = glm::length(config.target - config.position);
    if (!std::isfinite(distance) || distance < 0.00001f ||
        !(config.fovDegrees > 0 && config.fovDegrees < 180) ||
        !(config.nearPlane > 0 && config.farPlane > config.nearPlane))
        throw std::runtime_error("Invalid camera position, field of view or clipping planes");
}

glm::vec3 Camera::forward() const {
    return glm::normalize(state_.target - state_.position);
}

void Camera::update(CameraConfig config) {
    const Camera validated(config);
    state_ = validated.state_;
}

glm::mat4 Camera::view() const {
    const auto f = forward();
    return glm::lookAtRH(state_.position, state_.target, glm::cross(right(f), f));
}

glm::mat4 Camera::proj(float aspect) const {
    auto p = glm::perspectiveRH_ZO(glm::radians(state_.fovDegrees), aspect, state_.farPlane, state_.nearPlane);
    p[1][1] *= -1.0f;
    return p;
}

glm::mat4 Camera::guizmo_proj(float aspect) const {
    return glm::perspectiveRH_NO(glm::radians(state_.fovDegrees), aspect, state_.nearPlane, state_.farPlane);
}

CameraRay Camera::screen_to_ray(glm::vec2 uv, float aspect) const {
    const auto near = glm::inverse(proj(aspect) * view()) * glm::vec4(uv * 2.0f - 1.0f, 1.0f, 1.0f);
    return {state_.position, glm::normalize(glm::vec3(near) / near.w - state_.position)};
}

CameraUBO Camera::uniforms(float aspect) const {
    const auto v = view();
    const auto p = proj(aspect);
    const auto f = forward();
    const float fov = glm::radians(state_.fovDegrees);
    const auto vp = p * v;
    return {v, p, vp, glm::inverse(vp), {state_.position, fov}, {f, state_.nearPlane}};
}

void Camera::rotate(float dx, float dy) {
    if (dx == 0 && dy == 0)
        return;
    const auto f = forward();
    const auto distance = glm::length(state_.target - state_.position);
    const float yaw = std::atan2(f.x, -f.z) + dx * 0.005f;
    const float pitch = std::clamp(std::asin(std::clamp(f.y, -1.0f, 1.0f)) - dy * 0.005f, -1.56f, 1.56f);
    const glm::vec3 direction{std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch)};
    if (state_.mode == CameraMode::orbit)
        state_.position = state_.target - direction * distance;
    else
        state_.target = state_.position + direction * distance;
}

void Camera::pan(float dx, float dy) {
    const auto f = forward();
    const auto r = right(f);
    const auto speed = glm::length(state_.target - state_.position) * 0.002f;
    const auto displacement = (r * -dx + glm::cross(r, f) * dy) * speed;
    state_.target += displacement;
    state_.position += displacement;
}

void Camera::zoom(float amount) {
    const float distance = glm::length(state_.target - state_.position);
    const float limit = std::min(state_.nearPlane, distance);
    state_.position = state_.target - forward() * std::clamp(distance * std::exp(-0.15f * amount),
                                                            limit, std::max(state_.farPlane, distance));
}

void Camera::move(glm::vec3 axes, float seconds, bool fast) {
    if (glm::dot(axes, axes) <= 0)
        return;
    const auto f = forward();
    auto direction = right(f) * axes.x + up * axes.y + f * axes.z;
    const auto length = glm::length(direction);
    if (length > 1.0f)
        direction /= length;
    const auto movement = direction * (std::clamp(seconds, 0.0f, 0.10f) * (fast ? 12.0f : 3.0f));
    state_.position += movement;
    state_.target += movement;
}
}
