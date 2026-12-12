#include "scene/SceneSerializer.hpp"
#include "TestDirectory.hpp"
#include "scene/ViewportMath.hpp"
#include "sandbox/BatchRenderer2D.hpp"

using namespace vsb;
using test::check;

int main() {
    SceneDocument doc;
    auto& scene = doc.scene;
    auto& bus = doc.commands;
    SceneEntity parent;
    parent.identity = {"p","Root"};
    parent.transform = {{3,4,0},{0,0,90},{2,2,1}};
    scene.insert(parent);
    SceneEntity child;
    child.identity = {"c","Child"};
    child.parent = "p";
    child.sprite2D.emplace();
    child.transform.position.x = 2;
    scene.insert(child);
    auto leaf = child;
    leaf.identity = {"leaf","Leaf"};
    leaf.parent = "c";
    leaf.transform.position.y = 1;
    leaf.mesh = MeshComponent{"cube"};
    scene.insert(leaf);
    const auto sprites = collectSprites2D(scene);
    const auto expected = glm::vec3(1,12,0);
    check(sprites.size() == 2 && glm::distance(glm::vec3(sprites[1].world[3]), expected) < .001f,
          "batch uses grandparent world transform");
    check(scene.pick_entity(expected + glm::vec3(0,0,10), {0,0,-1}) == "leaf", "mesh shares world");
    parent.transform.position.x += 7;
    scene.replace(parent);
    check(glm::abs(collectSprites2D(scene)[1].world[3].x - 8) < .001f, "dirty descendants");
    parent.transform.position.x -= 7;
    scene.replace(parent);
    scene.update_world_transforms();
    auto matrix = scene.world("c").world_matrix;
    check(glm::distance(glm::vec3(matrix[3]),glm::vec3(3,8,0)) < .001f, "inherit");
    matrix[3].y += 2;
    auto local = decomposeTransform(parentLocal(scene, "p", matrix));
    check(local && glm::abs(local->position.x - 3) < .001f, "gizmo inverse");
    bus.preview(PreviewSource::gizmo,"c",*local);
    bus.finishPreview(PreviewSource::gizmo);
    bus.execute(ReparentEntity{"c","",true});
    scene.update_world_transforms();
    for (int i=0; i<4; ++i)
        check(glm::distance(scene.world("c").world_matrix[i],matrix[i]) < .001f, "keep world");
    check(bus.undo() && scene.entity("c").parent == "p", "undo reparent");
    bool rejected = false;
    try { bus.execute(ReparentEntity{"p","c",true}); } catch (const std::invalid_argument&) { rejected = true; }
    check(rejected && scene.entity("p").parent.empty(), "cycle");
    auto copies = bus.execute(duplicateSubtree(scene,"p"));
    check(scene.entity(copies[1]).parent == copies[0], "remap");
    auto more = bus.execute(duplicateSubtree(scene,"p"));
    check(more[0] != copies[0] && scene.entity(more[1]).parent == more[0], "collision");
    bus.execute(DeleteEntity{more[0]});
    check(!scene.contains(more[2]) && !scene.contains(more[1]) && bus.undo() && scene.contains(more[1]) && bus.redo(), "delete");
    check(bus.undo() && bus.undo() && !scene.contains(more[0]) && !scene.contains(more[1]), "atomic copy");
    test::TestDirectory tmp("hierarchy test");
    doc.name = "Hierarchy";
    doc.source = tmp.path / "scene.vsb.toml";
    doc.pipeline = tmp.path / "missing pipeline.toml";
    save_scene(doc,doc.source);
    auto loaded = load_scene(doc.source);
    check(loaded->scene.entity("c").parent == "p" && loaded->scene.entity("p").parent.empty(), "roundtrip");
    auto other = parent;
    other.identity = {"other","Other"};
    other.transform.scale.x = 3;
    other.transform.rotation_deg.z = 45;
    scene.insert(other);
    rejected = false;
    try { bus.execute(ReparentEntity{"c","other",true}); } catch (const std::invalid_argument&) { rejected = true; }
    check(rejected && scene.entity("c").parent == "p", "shear");
}
