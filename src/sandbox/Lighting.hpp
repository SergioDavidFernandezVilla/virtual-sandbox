#pragma once
#include "scene/Components.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace vsb {
inline glm::mat4 directionalLightSpace(glm::vec3 toSun, SceneBounds world, unsigned resolution) {
    const auto center = (world.min + world.max) * 0.5f;
    const float radius = std::max(glm::length(world.max - world.min) * 0.55f, 0.5f);
    const auto up = std::abs(toSun.y) > 0.98f ? glm::vec3(0, 0, 1) : glm::vec3(0, 1, 0);
    const auto view = glm::lookAtRH(toSun * radius * 2.0f, glm::vec3(0), up);
    const glm::vec3 origin = view * glm::vec4(center, 1);
    const float texel = (2 * radius) / static_cast<float>(resolution);
    const float x = std::round(origin.x / texel) * texel;
    const float y = std::round(origin.y / texel) * texel;
    auto projection = glm::orthoRH_ZO(x - radius, x + radius, y - radius, y + radius,
                                     -origin.z + radius, -origin.z - radius);
    projection[1][1] = -projection[1][1];
    projection[3][1] = -projection[3][1];
    return projection * view;
}
}
