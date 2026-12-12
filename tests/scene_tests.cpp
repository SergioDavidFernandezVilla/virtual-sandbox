#include "scene/SceneSerializer.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

using namespace vsb;

namespace {
void require(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

template<class F>
void rejects(F callback) {
    try { callback(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid scene operation");
}

CreateEntity create(std::string id, std::string parent, glm::vec3 position) {
    SceneEntity value;
    value.identity = {id, id};
    value.parent = std::move(parent);
    value.transform.position = position;
    value.mesh = MeshComponent{"cube", {0.2f, 0.4f, 0.6f, 1}, true};
    return {value};
}
}

int main() {
    try {
        auto document = SceneDocument{};
        auto& scene = document.scene;
        auto& bus = document.commands;
        document.source = std::filesystem::absolute("source.vsb.toml");
        document.name = "Test";
        document.resolution = {640, 360};
        document.pipeline = std::filesystem::absolute("pipeline.toml");
        const auto created = bus.execute(BatchCommand{
            create("root", "", {1, 0, 0}), create("mid", "root", {0, 2, 0}),
            create("leaf", "mid", {0, 0, 3})});
        require(created.size() == 3 && bus.undoDepth() == 1, "Batch must consume a single undo entry");
        scene.update_world_transforms();
        require(glm::vec3(scene.world("leaf").world_matrix[3]) == glm::vec3(1, 2, 3), "World propagation");
        rejects([&] { bus.execute(ReparentEntity{"root", "leaf"}); });
        rejects([&] { bus.execute(ReparentEntity{"root", "root"}); });
        require(bus.undo() && !scene.contains("root") && !scene.contains("leaf"), "Undo entire batch");
        require(bus.redo() && scene.contains("leaf"), "Redo entire batch");

        const auto leaf = scene.entity("leaf");
        bus.execute(DeleteEntity{"mid"});
        require(!scene.contains("leaf") && !scene.contains("mid"), "Recursive deletion");
        require(bus.undo() && scene.entity("leaf") == leaf && scene.entity("mid").parent == "root", "Subtree restore");
        require(bus.redo() && !scene.contains("leaf"), "Subtree redo");
        bus.validateMesh([](const std::string&) { throw std::invalid_argument("Unavailable mesh"); });
        rejects([&] { bus.undo(); });
        require(!scene.contains("mid") && !scene.contains("leaf"), "Undo preflight must preserve the whole subtree");
        bus.validateMesh({});
        require(bus.undo(), "Restore subtree after mesh cache is available");
        const auto depth = bus.undoDepth();
        const auto nextId = scene.availableId();
        rejects([&] { bus.execute(BatchCommand{create("", "root", {0, 0, 0}),
            SetTransform{"leaf", glm::vec3(20), {}, {}}, ReparentEntity{"root", "leaf"}}); });
        require(bus.undoDepth() == depth && bus.can_redo() && scene.entity("leaf") == leaf &&
            scene.availableId() == nextId, "Atomic rollback preserves scene and history");

        bus.execute(ReparentEntity{"leaf", "", true});
        scene.update_world_transforms();
        require(glm::vec3(scene.world("leaf").world_matrix[3]) == glm::vec3(1, 2, 3), "Preserve world on reparent");
        require(bus.undo(), "Undo reparent");
        auto edit = leaf.transform;
        edit.position.x += 3;
        bus.preview(PreviewSource::inspector, "leaf", edit);
        edit.position.x += 1;
        bus.preview(PreviewSource::inspector, "leaf", edit);
        require(scene.entity("leaf").transform == edit && bus.undoDepth() == depth, "Drag preview");
        bus.finishPreview(PreviewSource::inspector);
        require(bus.undoDepth() == depth + 1 && bus.undo() && scene.entity("leaf") == leaf, "Single drag commit");
        bus.execute(SetLight{"leaf", LightEdit{LightComponent::Point, glm::vec3{0.3f}, 2.0f, 5.0f}});
        const auto beforeLightDrag = bus.undoDepth();
        bus.preview(PreviewSource::inspector, SetLight{"leaf", LightEdit{{}, {}, 4.0f, {}}});
        bus.preview(PreviewSource::inspector, SetLight{"leaf", LightEdit{{}, {}, 8.0f, {}}});
        require(bus.undoDepth() == beforeLightDrag && scene.entity("leaf").light->intensity == 8.0f, "Live light preview");
        bus.finishPreview(PreviewSource::inspector);
        require(bus.undoDepth() == beforeLightDrag + 1 && bus.undoLabel() == "Edit Light", "One labeled light command");
        require(bus.undo() && scene.entity("leaf").light->intensity == 2.0f && bus.redoLabel() == "Edit Light", "Undo light gesture");
        require(bus.redo() && scene.entity("leaf").light->intensity == 8.0f, "Redo light gesture");
        const auto mesh = scene.entity("leaf").mesh;
        bus.preview(PreviewSource::inspector, SetMesh{"leaf", MeshEdit{{}, glm::vec4{0.2f}, {}}});
        bus.cancelPreview(PreviewSource::inspector);
        require(scene.entity("leaf").mesh == mesh && bus.undoDepth() == beforeLightDrag + 1, "Cancel mesh gesture");

        document.camera2D = {{13, -8}, 1.5f};
        auto withSprite = scene.entity("leaf");
        withSprite.sprite2D.emplace().kind = Shape2D::ring;
        withSprite.sprite2D->size = {32, 32};
        withSprite.sprite2D->thickness = 6;
        withSprite.sprite2D->layer = -2;
        withSprite.sprite2D->zOrder = 3;
        scene.replace(withSprite);
        bus.execute(DeleteEntity{"leaf"});
        require(bus.undo() && scene.entity("leaf") == withSprite, "Undo preserves sprite2d");
        require(bus.redo() && !scene.contains("leaf") && bus.undo() && scene.entity("leaf") == withSprite,
                "Redo preserves sprite2d snapshot");

        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto path = std::filesystem::absolute("test-" + std::to_string(stamp) + ".vsb.toml");
        save_scene(document, path);
        require(!bus.dirty_since_save(), "Save point");
        bus.execute(SetMetadata{"leaf", "New name"});
        require(bus.dirty_since_save() && bus.undo() && !bus.dirty_since_save(), "Undo returns to saved revision");
        const auto loaded = load_scene(path);
        require(loaded->resolution == document.resolution && loaded->pipeline == document.pipeline &&
            loaded->camera2D == document.camera2D &&
            loaded->scene.orderedIds() == scene.orderedIds(), "Scene settings and hierarchy round-trip");
        for (const auto& id : scene.orderedIds())
            require(loaded->scene.entity(id) == scene.entity(id), "Components round-trip");
        save_scene(document, path);
        std::filesystem::remove(path);

        Scene picking;
        CommandBus pickBus(picking);
        pickBus.execute(BatchCommand{create("near", "", {0, 0, 2}), create("far", "", {0, 0, -1})});
        require(picking.pick_entity({0, 0, 5}, {0, 0, -1}) == "near", "Pick nearest");
        pickBus.execute(SetMesh{"near", MeshEdit{{}, {}, false}});
        require(picking.pick_entity({0, 0, 5}, {0, 0, -1}) == "far", "Ignore invisible mesh");
        require(!picking.pick_entity({3, 0, 5}, {0, 0, -1}), "Miss outside bounds");
        const auto ray = Camera(CameraConfig{}).screen_to_ray({0.5f, 0.5f}, 1.0f);
        require(glm::dot(ray.direction, glm::normalize(-ray.origin)) > 0.9999f, "Center ray follows camera");
        std::cout << "Scene tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
