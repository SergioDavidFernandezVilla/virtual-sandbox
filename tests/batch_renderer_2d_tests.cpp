#include "sandbox/BatchRenderer2D.hpp"
#include <iostream>
#include <stdexcept>

using namespace vsb;
namespace {
void check(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

Sprite2DItem item(float id, int layer, int z, std::string texture = {}, Shape2D kind = Shape2D::quad) {
    Sprite2DItem result{{}, glm::mat4{1}};
    result.sprite.kind = kind;
    result.sprite.layer = layer;
    result.sprite.zOrder = z;
    result.sprite.texture = std::move(texture);
    result.world[3].x = id;
    return result;
}
}

int main() try {
    const Sprite2DItem sprites[]{item(1, 2, 0, "a"), item(2, 1, 1, "a"), item(3, 1, 1, "b"),
        item(4, 1, 0, "a"), item(5, 1, 1, "a", Shape2D::heatmap), item(6, 1, 1, "a")};
    const auto exact = packSprites2D(sprites, 6);
    check(exact.size() == 1 && exact[0].instances.size() == 6, "Exact page limit");
    const auto& batch = exact[0];
    const float expected[]{4, 2, 3, 5, 6, 1};
    for (std::size_t i = 0; i < batch.instances.size(); ++i)
        check(batch.instances[i].originSize.x == expected[i], "Layer/z sort was not stable");
    check(batch.draws.size() == 4 && batch.draws[0].count == 2 && batch.draws[1].texture == "b" &&
          batch.draws[2].material == Material2D::heatmap && batch.draws[3].material == Material2D::texture &&
          batch.draws[3].first == 4 && batch.draws[3].count == 2, "Texture/material run split");
    const auto overflow = packSprites2D(sprites, 5);
    check(overflow.size() == 2 && overflow[1].draws.front().first == 0 &&
          overflow[1].instances.front().originSize.x == 1, "Page overflow changed order or instance offset");
    check(packSprites2D({}, 1).empty(), "Empty input allocated a page");
    bool rejected = false;
    try {
        (void)packSprites2D(sprites, 0);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    check(rejected, "Zero capacity accepted");

    Scene scene;
    SceneEntity parent, child;
    parent.identity.id = "parent";
    parent.transform.position = {2, 4, 0};
    parent.transform.scale = {2, 3, 1};
    scene.insert(parent);
    child.identity.id = "child";
    child.parent = "parent";
    child.transform.position = {1, 1, 0};
    child.sprite2D.emplace().kind = Shape2D::line;
    child.sprite2D->end = {4, 0};
    child.sprite2D->thickness = 2;
    child.sprite2D->color = {0.25f, 0.5f, 0.75f, 0.5f};
    scene.insert(child);
    const auto packed = packSprites2D(collectSprites2D(scene), 1);
    const auto& line = packed[0].instances[0];
    check(line.originSize == glm::vec4(8, 7, 6, 2) && line.axes == glm::vec4(2, 0, 0, 3) &&
          line.color == child.sprite2D->color && line.uv == child.sprite2D->uv &&
          line.form == glm::vec4(3, 0.25f, 2, 4), "Line ABI or inherited transform");
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
