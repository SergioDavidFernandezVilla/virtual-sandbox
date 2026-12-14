#pragma once
#include "core/Camera.hpp"

namespace vsb {
inline CameraConfig alignedCamera(CameraConfig camera, int axis, float sign) {
    const float distance = glm::distance(camera.position,camera.target);
    camera.position = camera.target;
    camera.position[axis] += sign * distance;
    return camera;
}
}
