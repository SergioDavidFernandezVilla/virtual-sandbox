#include "editor/EditorLayout.hpp"
#include "editor/Gizmo.hpp"
#include "scene/CommandBus.hpp"
#include "sandbox/RenderGraph.hpp"
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace vsb;
namespace {
void check(bool condition, std::source_location where = std::source_location::current()) {
    if (!condition)
        throw std::runtime_error("Viewport invariant failed at line " + std::to_string(where.line()));
}
SceneEntity entity(std::string id) {
    SceneEntity result;
    result.identity = {id, id};
    return result;
}
void picking() {
    Scene scene;
    auto parent = entity("parent");
    parent.transform.position.z = 2;
    parent.transform.scale = {2, 1, .5f};
    scene.insert(parent);
    auto far = entity("far");
    far.mesh = MeshComponent{"box"};
    scene.insert(far);
    auto child = entity("near");
    child.parent = "parent";
    child.mesh = MeshComponent{"triangle"};
    scene.insert(child);
    PickMeshes meshes{{"triangle", {{{-.5f, -.5f, 0}, {.5f, -.5f, 0}, {0, .5f, 0}}, {0, 1, 2}}}};
    check(scene.pick_entity({0, 0, 5}, {0, 0, -1}, &meshes) == "near");
    check(scene.pick_entity({.4f, .4f, 5}, {0, 0, -1}, &meshes) == "far");
    check(scene.pick_entity({.4f, .4f, 5}, {0, 0, -1}) == "near");
    child.mesh->visible = false;
    child.sprite2D.emplace().layer = 1;
    far.sprite2D.emplace().layer = 2;
    scene.replace(far);
    scene.replace(child);
    check(pickSprite(scene, {0, 0}) == "far");
    child.sprite2D->layer = 2;
    child.sprite2D->zOrder = 3;
    scene.replace(child);
    check(pickSprite(scene, {0, 0}) == "near");
    check(pickSprite(scene, {4, 4}).empty());
}

void handles() {
    Gizmo g;
    CameraConfig config;
    config.position = {0, 0, 5};
    g.setup(Camera(config), {}, {800, 600}, {800, 600}, false);
    TransformComponent parent;
    parent.rotation_deg.z = 90;
    parent.scale = glm::vec3(2);
    auto world = localMatrix(parent);
    g.pivot(world, {});
    auto drag = [&](int id, glm::vec2 end) { return g.transform(id, {400, 228}, end, glm::inverse(world)); };
    g.tool = Tool::move;
    check(drag(0, {400, 200}).value().position.x > 0);
    check(!drag(2, {410, 200}));
    check(!drag(3, {410, 200}));
    check(drag(5, {420, 200}).value().position.y < 0);
    g.local = false;
    g.pivot(world, {});
    check(drag(0, {420, 228}).value().position.y < 0);
    g.tool = Tool::rotate;
    check(std::abs(drag(2, {328, 300}).value().rotation_deg.z - 90) < .01f);
    g.tool = Tool::scale;
    check(drag(0, {430, 228}).value().scale.y > 1);
    check(drag(6, {430, 228}).value().scale.z > 1);
    g.setup(Camera(config), {}, {800, 600}, {800, 600}, true);
    g.pivot(glm::mat4(1), {});
    check(drag(6, {430, 228}).value().scale.z == 1);
    for (int axis = 0; axis < 3; ++axis)
        for (float sign : {1.f, -1.f}) {
            Camera c(alignedCamera(config, axis, sign));
            auto ray = c.screen_to_ray({.5f, .5f}, 1);
            check(std::abs(ray.direction[axis] + sign) < .001f);
        }
}

void gestures() {
    Interaction input;
    input.press({0, 0}, -1, false, false);
    input.motion({1, 1});
    check(input.gesture == Gesture::pending);
    input.motion({10, 0});
    input.motion({0, 0});
    check(input.gesture == Gesture::camera);
    input.press({0, 0}, 0, false, true);
    check(input.gesture != Gesture::handle);
    input.press({0, 0}, 0, true, false);
    input.motion({10, 0});
    check(input.gesture == Gesture::handle);
    Scene scene;
    scene.insert(entity("item"));
    CommandBus bus(scene);
    TransformComponent value;
    constexpr auto source = PreviewSource::gizmo;
    for (int i = 1; i <= 10; ++i) {
        value.position.x = float(i);
        bus.preview(source, "item", value);
    }
    bus.finishPreview(source);
    check(bus.undoDepth() == 1 && bus.undo() && bus.redo());
    bus.preview(source, "item", TransformComponent{});
    bus.cancelPreview(source);
    check(scene.entity("item").transform == value && bus.undoDepth() == 1);
}

void depth() {
    rg::Graph graph;
    graph.resources["z"] = {rg::Kind::depth};
    rg::Planner planner;
    auto use = [&](rg::Use type) {
        const rg::UseOf request{"z", type};
        return planner.before(graph, {&request, 1});
    };
    use(rg::Use::depth_write);
    auto read = use(rg::Use::depth_load);
    check(read.size() == 1 && read[0].newLayout == rg::Layout::depth_readonly &&
          read[0].destination.access == rg::depth_read && read[0].source.access == rg::depth_write);
    check(use(rg::Use::depth_load).empty());
    auto write = use(rg::Use::depth_write);
    check(write.size() == 1 && write[0].oldLayout == rg::Layout::depth_readonly &&
          write[0].source.stages == (rg::early_depth | rg::late_depth));
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2)
        return 1;
    const std::string test = argv[1];
    if (test == "picking")
        picking();
    else if (test == "handles")
        handles();
    else if (test == "gestures")
        gestures();
    else if (test == "depth")
        depth();
    else
        return 1;
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
