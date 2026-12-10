#pragma once
#include <glm/glm.hpp>
#include <cstddef>

namespace vsb {
enum class CameraMode { orbit, free };

struct CameraConfig {
    CameraMode mode = CameraMode::orbit;
    glm::vec3 position{0.0f, 1.5f, 4.0f};
    glm::vec3 target{0.0f};
    float fovDegrees = 60.0f;
    float nearPlane = 0.05f;
    float farPlane = 200.0f;
    bool operator==(const CameraConfig&) const = default;
};

struct alignas(16) CameraUBO {
    glm::mat4 view;
    glm::mat4 proj;
    glm::mat4 view_proj;
    glm::mat4 inv_view_proj;
    glm::vec4 position_fov;
    glm::vec4 forward_near;
};

static_assert(sizeof(CameraUBO) == 288 && offsetof(CameraUBO, forward_near) == 272);

struct CameraRay { glm::vec3 origin, direction; };

class Camera {
public:
    explicit Camera(CameraConfig config);
    CameraUBO uniforms(float aspect) const;
    glm::mat4 view() const;
    glm::mat4 proj(float aspect) const;
    glm::mat4 guizmo_proj(float aspect) const;
    CameraRay screen_to_ray(glm::vec2 uv, float aspect) const;
    CameraMode mode() const { return state_.mode; }
    const CameraConfig& state() const { return state_; }
    void update(CameraConfig config);
    void setMode(CameraMode mode) { state_.mode = mode; }
    void reset() { state_ = initial_; }

    void rotate(float dx, float dy);
    void pan(float dx, float dy);
    void zoom(float amount);
    void move(glm::vec3 axes, float seconds, bool fast);

private:
    glm::vec3 forward() const;
    CameraConfig initial_;
    CameraConfig state_;
};
}
