#include "scene/ViewportMath.hpp"
#include "core/Camera.hpp"
#include "TestDirectory.hpp"

using namespace vsb;
using test::check;

int main() {
    Camera2D camera{{1,2},2};
    const glm::vec2 size{800,600}, uv{.75f,.25f};
    const auto anchor = worldPoint(camera,size,uv);
    check(anchor == glm::vec2(101,77), "projection");
    zoomAt(camera,size,uv,2);
    check(glm::distance(anchor,worldPoint(camera,size,uv)) < .001f, "cursor zoom");
    check(!pastThreshold({1,1},{2,2}) && pastThreshold({2,0},{2,2}), "physical drag");

    Scene scene;
    SceneEntity parent;
    parent.identity = {"p","Parent"};
    parent.transform.rotation_deg.z = 90;
    parent.transform.scale = {-2,3,1};
    scene.insert(parent);
    SceneEntity item;
    item.parent = "p";
    item.sprite2D.emplace().size = {6,1};
    for (auto id : {"a","b"}) {
        item.identity = {id,id};
        scene.insert(item);
    }
    check(pickSprite(scene,{0,5}) == "b" && pickSprite(scene,{2,0}).empty(), "oriented + stable");
    auto a = scene.entity("a");
    a.sprite2D->zOrder = 5;
    scene.replace(a);
    check(pickSprite(scene,{0,0}) == "a", "z");
    item.sprite2D->layer = 1;
    scene.replace(item);
    check(pickSprite(scene,{0,0}) == "b", "layer");
    item.sprite2D->visible = false;
    scene.replace(item);
    check(pickSprite(scene,{0,0}) == "a", "hidden");
    a.sprite2D->kind = Shape2D::line;
    a.sprite2D->end = {0,4};
    scene.replace(a);
    check(pickSprite(scene,{-10,0}) == "a", "line");
    parent.transform.rotation_deg.x = 90;
    scene.replace(parent);
    check(pickSprite(scene,{100,100}).empty(), "edge on");

    CameraConfig config;
    config.position = {0,0,10};
    const auto ray = Camera(config).screen_to_ray({.5f,.5f}, 1.5f);
    for (auto id : {"far","near"}) {
        SceneEntity mesh;
        mesh.identity = {id,id};
        mesh.mesh = MeshComponent{"cube"};
        mesh.transform.position.z = id[0] == 'f' ? 0.f : 5.f;
        mesh.transform.scale.z = id[0] == 'f' ? 4.f : .25f;
        scene.insert(mesh);
    }
    check(scene.pick_entity(ray.origin, ray.direction) == "near", "nearest scaled");
    check(!scene.pick_entity({10,10,10}, ray.direction), "empty");
}
