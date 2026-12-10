#include "scene/Components.hpp"
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>

namespace vsb {
glm::mat4 localMatrix(const TransformComponent& transform) {
    return glm::translate(glm::mat4{1}, transform.position) *
           glm::mat4_cast(glm::quat(glm::radians(transform.rotation_deg))) *
           glm::scale(glm::mat4{1}, transform.scale);
}

std::optional<TransformComponent> decomposeTransform(const glm::mat4& matrix, bool exact) {
    TransformComponent result;
    result.position = glm::vec3(matrix[3]);
    glm::mat3 basis(matrix);
    for (glm::length_t axis = 0; axis < 3; ++axis) {
        const auto original = basis[axis];
        for (glm::length_t previous = 0; previous < axis; ++previous)
            basis[axis] -= glm::dot(original, basis[previous]) * basis[previous];
        const auto length = glm::length(basis[axis]);
        if (!std::isfinite(length) || length < 1e-6f)
            return {};
        result.scale[axis] = length;
        basis[axis] /= length;
    }
    if (glm::determinant(basis) < 0) {
        basis[0] = -basis[0];
        result.scale.x = -result.scale.x;
    }
    result.rotation_deg = glm::degrees(glm::eulerAngles(glm::quat_cast(basis)));
    if (exact) {
        const auto rebuilt = localMatrix(result);
        for (glm::length_t col = 0; col < 3; ++col) {
            const auto tolerance = 1e-4f * std::max(1.0f, glm::length(glm::vec3(matrix[col])));
            if (glm::length(glm::vec3(rebuilt[col] - matrix[col])) > tolerance)
                return {};
        }
    }
    return result;
}
}
