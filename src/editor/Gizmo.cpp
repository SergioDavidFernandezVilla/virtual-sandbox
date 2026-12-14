#include "editor/Gizmo.hpp"
#include <glm/ext/matrix_transform.hpp>
#include <cmath>

namespace vsb {
void Interaction::press(glm::vec2 point, int hit, bool navigate, bool locked) {
    start = last = point;
    pan = navigate;
    handle = locked ? -1 : hit;
    gesture = handle >= 10  ? Gesture::hud
              : handle >= 0 ? Gesture::handle
              : navigate    ? Gesture::camera
                            : Gesture::pending;
}
void Interaction::motion(glm::vec2 point) {
    if (gesture == Gesture::pending && pastThreshold(point - start, glm::vec2(1)))
        gesture = Gesture::camera;
}

void Gizmo::setup(const Camera& view, Camera2D two, glm::vec2 resolution, glm::vec2 display, bool twoD) {
    camera = view;
    ortho = two;
    extent = resolution;
    size = display;
    flat = twoD;
    vp = camera.proj(extent.x / extent.y) * camera.view();
    radius = 0;
}

glm::vec2 Gizmo::project(glm::vec3 point) const {
    if (flat)
        return size * (.5f + (glm::vec2(point) - ortho.pos) * glm::vec2(1, -1) * ortho.zoom / extent);
    const auto clip = vp * glm::vec4(point, 1);
    return (.5f + .5f * glm::vec2(clip) / clip.w) * size;
}

CameraRay Gizmo::ray(glm::vec2 pixel) const {
    if (flat)
        return {{worldPoint(ortho, extent, pixel / size), world[3].z + 1}, {0, 0, -1}};
    return camera.screen_to_ray(pixel / size, extent.x / extent.y);
}

void Gizmo::pivot(const glm::mat4& matrix, TransformComponent value) {
    initial = value;
    world = matrix;
    basis = glm::mat3(1);
    if (local) {
        basis[0] = glm::normalize(glm::vec3(world[0]));
        basis[2] = glm::normalize(glm::cross(basis[0], glm::vec3(world[1])));
        basis[1] = glm::cross(basis[2], basis[0]);
    }
    const auto clip = vp * world[3];
    if (flat)
        radius = 72 * extent.y / (size.y * ortho.zoom);
    else if (clip.w > 0 && clip.z > 0 && clip.z < clip.w)
        radius = 144 * clip.w / (size.y * std::abs(camera.proj(extent.x / extent.y)[1][1]));
}

std::optional<TransformComponent> Gizmo::transform(int handle, glm::vec2 start, glm::vec2 current,
                                                   const glm::mat4& inverseParent) const {
    if (radius <= 0 || handle < 0 || handle > 6 || tool == Tool::select)
        return {};
    const glm::vec3 center(world[3]), axis = basis[handle % 3];
    const auto a = ray(start), b = ray(current);
    auto result = initial;
    if (current == start)
        return result;
    if (tool == Tool::scale && handle == 6) {
        const auto delta = current - start;
        const float factor = std::exp(glm::clamp((delta.x - delta.y) / 90.f, -6.f, 6.f));
        result.scale *= glm::vec3(factor, factor, flat ? 1.f : factor);
        return result;
    }
    // A ray off the pivot can look well-conditioned even when the axis projects to a point.
    const float alignment = std::abs(glm::dot(axis, ray(project(center)).direction));
    const bool planar = tool == Tool::rotate || handle >= 3;
    if (planar ? alignment < .025f : alignment > .995f)
        return {};
    glm::mat4 change(1);
    if (planar) {
        auto plane = [&](CameraRay r) -> std::optional<glm::vec3> {
            const float d = glm::dot(r.direction, axis);
            if (std::abs(d) < .025f)
                return {};
            const float t = glm::dot(center - r.origin, axis) / d;
            if (t < 0)
                return {};
            return r.origin + t * r.direction - center;
        };
        auto u = plane(a), v = plane(b);
        if (!u || !v)
            return {};
        if (tool == Tool::move)
            change = glm::translate(change, *v - *u);
        else {
            if (glm::length(*u) < radius * .02f || glm::length(*v) < radius * .02f)
                return {};
            change = glm::rotate(change, std::atan2(glm::dot(axis, glm::cross(*u, *v)), glm::dot(*u, *v)), axis);
        }
    } else {
        auto along = [&](CameraRay r) -> std::optional<float> {
            const auto offset = r.origin - center;
            const float k = glm::dot(axis, r.direction), denom = 1 - k * k;
            if (denom < .01f)
                return {};
            return (glm::dot(offset, axis) - k * glm::dot(offset, r.direction)) / denom;
        };
        const auto u = along(a), v = along(b);
        if (!u || !v)
            return {};
        if (tool == Tool::move)
            change = glm::translate(change, axis * (*v - *u));
        else {
            const float factor = glm::clamp(1 + (*v - *u) / radius, .001f, 1000.f);
            if (local) {
                result.scale[handle] *= factor;
                return result;
            }
            glm::vec3 scale(1);
            scale[handle] = factor;
            change = glm::scale(change, scale);
        }
    }
    const auto matrix =
        inverseParent * glm::translate(glm::mat4(1), center) * change * glm::translate(glm::mat4(1), -center) * world;
    if (tool == Tool::move) {
        result.position = glm::vec3(matrix[3]);
        return result;
    }
    return decomposeTransform(matrix, true);
}
} // namespace vsb
