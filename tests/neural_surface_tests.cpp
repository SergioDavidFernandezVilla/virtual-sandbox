#include "sandbox/NeuralSurface.hpp"
#include "sandbox/NeuralModel.hpp"
#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include <fstream>
#include <iostream>

using namespace vsb;
namespace fs = std::filesystem;
void check(bool ok, int line) {
    if (!ok)
        throw std::runtime_error("Surface regression at line " + std::to_string(line));
}
#define CHECK(test) check((test), __LINE__)

int main(int, char** argv) try {
    const fs::path dir = argv[1];
    auto doc = load_scene(dir / "scene.vsb.toml");
    auto n = doc->scene.entity("torus").neural.value();
    SurfaceCache cache;
    std::weak_ptr<const NeuralSurface> weak;
    {
        auto cached = cache.load(dir / n.model);
        weak = cached;
        CHECK(cached == cache.load(dir / "." / n.model));
    }
    cache.prune();
    CHECK(weak.expired());
    NeuralSurface model(dir / n.model);
    n.maxSteps = 57;
    n.shadows = false;
    n.ao = .66f;
    doc->commands.execute(SetNeural{"torus", n});
    CHECK(doc->commands.dirty_since_save() && doc->commands.undo());
    CHECK(doc->scene.entity("torus").neural->shadows && doc->commands.redo());
    const auto copy = fs::absolute("surface roundtrip.vsb.toml");
    save_scene(*doc, copy);
    auto restored = load_scene(copy)->scene.entity("torus").neural.value();
    CHECK(fs::equivalent(copy.parent_path() / pathFromText(restored.model), dir / n.model));
    restored.model = n.model;
    CHECK(restored == n);
    fs::remove(copy);
    auto rejects = [](const fs::path& path) {
        try {
            NeuralSurface bad(path);
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    CHECK(rejects(dir / "missing.vsbnn"));
    CHECK(rejects(dir.parent_path() / "neural_sdf_train/initial.vsbnn"));
    const auto file = "surface test.vsbnn";
    ModelBytes bytes(4432);
    std::ifstream(dir / n.model, std::ios::binary).read(reinterpret_cast<char*>(bytes.data()), 4432);
    NeuralModel metadata{};
    auto decoded = decodeModel(bytes, metadata);
    metadata.dtype = 1;
    auto fp = encodeModel(decoded, metadata);
    auto write = [&] {
        std::ofstream(file, std::ios::binary).write(reinterpret_cast<char*>(fp.data()), fp.size());
    };
    write();
    CHECK(NeuralSurface(file).packed == model.packed);
    fp.back() ^= std::byte{1};
    write();
    CHECK(rejects(file));
    fs::remove(file);
    Scene scene;
    SceneEntity parent, child, plane;
    parent.identity.id = "parent";
    parent.transform.scale = {2, 3, 1};
    scene.insert(parent);
    child.identity.id = "ring";
    child.neural = n;
    child.parent = "parent";
    scene.insert(child);
    plane.identity.id = "plane";
    plane.mesh = MeshComponent{"plane"};
    scene.insert(plane);
    PickMeshes meshes;
    meshes["plane"] = {{{-3, 0, -3}, {3, 0, -3}, {0, 0, 3}}, {0, 1, 2}};
    scene.setBounds("plane", {{-3, 0, -3}, {3, 0, 3}});
    auto pick = [&](float x) {
        return scene.pick_entity(
            {x, 4, 0}, {0, -1, 0}, &meshes,
            [&](const auto& params, auto o, auto d, float limit) { return model.trace(params, o, d, limit); });
    };
    CHECK(pick(0) == "plane");
    CHECK(pick(1.06f) == "ring");
    plane.transform.position.y = 2;
    scene.replace(plane);
    CHECK(pick(1.06f) == "plane");
    Camera camera(CameraConfig{});
    auto proj = camera.proj(1);
    auto depth = [&](float z) {
        auto clip = proj * glm::vec4(0, 0, z, 1);
        return clip.z / clip.w;
    };
    CHECK(depth(-1) > depth(-2) && depth(-2) > 0);
    for (auto scale : {glm::vec3(2), glm::vec3(2, 3, 1)}) {
        parent.transform.scale = scale;
        scene.replace(parent);
        scene.update_world_transforms();
        auto& w = scene.world("ring");
        auto normal = glm::transpose(glm::mat3(w.inv_world_matrix)) * glm::vec3(1, 1, 0);
        CHECK(std::abs(glm::dot(normal, glm::mat3(w.world_matrix) * glm::vec3(1, -1, 0))) < 1e-5f);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what();
    return 1;
}
