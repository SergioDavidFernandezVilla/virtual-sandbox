#include "editor/Gizmo.hpp"
#include <algorithm>
#include <cmath>

namespace vsb {
namespace {
using P = glm::vec2;
using Color = glm::vec4;
constexpr Color ink{1, .76f, .32f, 1}, white{.96f, .97f, 1, 1};
constexpr Color colors[]{{1, .32f, .29f, 1}, {.42f, .88f, .45f, 1}, {.29f, .61f, 1, 1}};
float distanceTo(P p, P a, P b) {
    const auto d = b - a;
    return glm::length(p - a - d * glm::clamp(glm::dot(p - a, d) / std::max(.001f, glm::dot(d, d)), 0.f, 1.f));
}
} // namespace

// Handles 0..2 are axes, 3..5 planes identified by their normal, 6 uniform scale.
// HUD targets 10..15 are the positive and negative ends of each world axis.
int Guides::build(const Gizmo& g, P pointer, int active, const Sprite2DComponent* sprite) {
    vertices.clear();
    flat = g.flat;
    vp = g.vp;
    world = g.world;
    int hit = -1;
    float best = 7.f;
    auto test = [&](int id, float d) {
        if (d < best) {
            hit = id;
            best = d;
        }
    };
    auto triangle = [&](P a, P b, P c, Color color) {
        for (auto p : {a, b, c})
            vertices.push_back({2.f * p / g.size - 1.f, color});
    };
    // Fade a one-pixel fringe without requiring wide lines or an MSAA attachment.
    auto fringe = [&](P a, P b, P outerA, P outerB, Color color) {
        const auto clear = Color(glm::vec3(color), 0.f);
        auto emit = [&](P p, Color tint) { vertices.push_back({2.f * p / g.size - 1.f, tint}); };
        emit(a, color);
        emit(b, color);
        emit(outerA, clear);
        emit(outerA, clear);
        emit(b, color);
        emit(outerB, clear);
    };
    auto line = [&](P a, P b, float width, Color color) {
        if (glm::length(b - a) < .001f)
            return;
        const auto normal = glm::normalize(P(a.y - b.y, b.x - a.x));
        const auto n = normal * (width * .5f - .5f);
        fringe(a + n, b + n, a + n + normal, b + n + normal, color);
        fringe(a - n, b - n, a - n - normal, b - n - normal, color);
        triangle(a + n, a - n, b + n, color);
        triangle(b + n, b - n, a - n, color);
    };
    auto disk = [&](P center, float radius, Color color) {
        P prev(radius, 0);
        for (int i = 1; i <= 24; ++i) {
            const float angle = i * .26179939f;
            P next = radius * P(std::cos(angle), std::sin(angle));
            triangle(center, center + prev, center + next, color);
            fringe(center + prev, center + next, center + prev + prev / radius, center + next + next / radius, color);
            prev = next;
        }
    };
    if (sprite) {
        const auto b = spriteBounds(*sprite, world);
        auto point = [&](float x, float y) {
            return g.project({b.center + .5f * (b.x * b.size.x * x + b.y * b.size.y * y), 0});
        };
        const P corners[]{point(-1, -1), point(1, -1), point(1, 1), point(-1, 1)};
        for (int i = 0; i < 4; ++i)
            line(corners[i], corners[(i + 1) % 4], 2, ink);
    }
    if (g.radius > 0 && g.tool != Tool::select) {
        const glm::vec3 center(world[3]);
        const auto origin = g.project(center);
        const auto axes = g.basis * g.radius;
        for (int i = 0; i < 3; ++i) {
            auto u = axes[(i + 1) % 3], v = axes[(i + 2) % 3];
            if (g.tool == Tool::rotate) {
                if (flat && i != 2)
                    continue;
                auto prev = g.project(center + u);
                for (int j = 1; j <= 96; ++j) {
                    const float angle = j * .065449847f;
                    const auto next = g.project(center + std::cos(angle) * u + std::sin(angle) * v);
                    test(i, distanceTo(pointer, prev, next));
                    line(prev, next, i == active ? 4.f : 2.5f, i == active ? ink : colors[i]);
                    prev = next;
                }
                continue;
            }
            if (g.tool == Tool::move && (!flat || i == 2)) {
                auto point = [&](float x, float y) { return g.project(center + x * u + y * v); };
                const P a = point(.23f, .23f), b = point(.45f, .23f), c = point(.45f, .45f), d = point(.23f, .45f);
                const glm::mat2 plane(b - a, d - a);
                if (std::abs(glm::determinant(plane)) > 14) {
                    const P uv = glm::inverse(plane) * (pointer - a);
                    if (glm::all(glm::lessThanEqual(glm::abs(uv - .5f), P(.56f))))
                        test(i + 3, 0);
                    Color tint = active == i + 3 ? ink : colors[i];
                    line(b, c, 1.5f, tint);
                    line(c, d, 1.5f, tint);
                    tint.a = .45f;
                    triangle(a, b, c, tint);
                    triangle(a, c, d, tint);
                }
            }
            if (flat && i == 2)
                continue;
            auto tip = g.project(center + axes[i]);
            if (glm::length(tip - origin) < 8)
                continue;
            const auto dir = glm::normalize(tip - origin), n = P(-dir.y, dir.x);
            test(i, distanceTo(pointer, origin + dir * 8.f, tip));
            const Color tint = active == i ? ink : colors[i];
            line(origin, tip - dir * 5.f, 3, tint);
            if (g.tool == Tool::move)
                triangle(tip, tip - dir * 13.f + n * 5.f, tip - dir * 13.f - n * 5.f, tint);
            else {
                line(tip - P(5, 0), tip + P(5, 0), 10, tint);
            }
        }
        if (g.tool == Tool::scale && glm::length(pointer - origin) < 9)
            hit = 6;
        disk(origin, g.tool == Tool::scale ? 6.f : 3.f, active == 6 ? ink : white);
    }
    if (!flat && g.size.x > 110 && g.size.y > 110) {
        P center(g.size.x - 51, 51);
        disk(center, 43, {.04f, .06f, .09f, .58f});
        std::array<glm::vec3, 6> ends;
        const auto view = g.camera.view();
        for (int i = 0; i < 6; ++i)
            ends[i] = glm::vec3(view[i / 2]) * (i % 2 ? -1.f : 1.f);
        std::array<int, 6> order{0, 1, 2, 3, 4, 5};
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return ends[a].z < ends[b].z; });
        for (int i : order) {
            const auto tip = center + P(ends[i].x, -ends[i].y) * 31.f;
            if (glm::length(pointer - tip) < 10)
                hit = 10 + i;
            auto tint = active == 10 + i ? ink : colors[i / 2];
            if (i % 2)
                tint *= Color(.7f, .7f, .7f, 1);
            line(center, tip, 2, tint);
            disk(tip, i % 2 ? 5.f : 9.f, tint);
            if (i % 2)
                continue;
            auto stroke = [&](P a, P b) { line(tip + a, tip + b, 1.6f, {.055f, .07f, .1f, 1}); };
            if (i == 0) {
                stroke({-3, -4}, {3, 4});
                stroke({-3, 4}, {3, -4});
            }
            if (i == 2) {
                stroke({-3, -4}, {0, 0});
                stroke({3, -4}, {0, 0});
                stroke({0, 0}, {0, 4});
            }
            if (i == 4) {
                stroke({-3, -4}, {3, -4});
                stroke({3, -4}, {-3, 4});
                stroke({-3, 4}, {3, 4});
            }
        }
    }
    return hit;
}
} // namespace vsb
