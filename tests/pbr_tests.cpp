#include "TestDirectory.hpp"
#include "sandbox/Lighting.hpp"
#include "sandbox/Manifest.hpp"
#include "scene/PlaySession.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

using namespace vsb;
using test::check;

namespace {
void lightSpace() {
    const SceneBounds bounds{{-3, 1, -5}, {7, 4, 6}};
    for (const auto direction : {glm::vec3(0, 1, 0), glm::normalize(glm::vec3(0.6f, 0.5f, -0.3f))}) {
        const auto projection = directionalLightSpace(direction, bounds, 2048);
        for (unsigned corner = 0; corner < 8; ++corner) {
            const glm::vec4 point{corner & 1 ? bounds.max.x : bounds.min.x, corner & 2 ? bounds.max.y : bounds.min.y,
                                  corner & 4 ? bounds.max.z : bounds.min.z, 1};
            const auto clip = projection * point;
            check(std::abs(clip.x) < 1 && std::abs(clip.y) < 1 && clip.z > 0 && clip.z < 1, "Shadow fit");
        }
        const auto center = glm::vec4((bounds.min + bounds.max) * 0.5f, 1);
        check((projection * (center + glm::vec4(direction, 0))).z > (projection * center).z, "Reverse-Z in light space");
    }
}

void graphBarriers() {
    using namespace vsb::rg;
    Graph graph;
    graph.resources = {{"shadow_map", {Kind::depth}}, {"hdr_scene", {Kind::image}}, {"bloom", {Kind::image}}};
    graph.passes = {
        {"shadow_map", "graphics", {{"shadow_map", Use::depth_write}}, {}},
        {"pbr_hdr", "graphics", {{"shadow_map", Use::sampled_read, fragment}, {"hdr_scene", Use::color_write}}, {}},
        {"bloom", "compute", {{"hdr_scene", Use::sampled_read, compute}, {"bloom", Use::storage_write, compute}}, {}}
    };
    graph.compile();
    Planner planner;
    planner.before(graph, graph.passes[0].uses);
    const auto pbr = planner.before(graph, graph.passes[1].uses);
    const auto shadow = std::ranges::find(pbr, "shadow_map", &Barrier::resource);
    check(shadow != pbr.end() && shadow->kind == Kind::depth && shadow->oldLayout == Layout::depth &&
          shadow->newLayout == Layout::sampled && shadow->source == Scope{early_depth | late_depth, depth_write} &&
          shadow->destination == Scope{fragment, sampled_read}, "Cannot sample shadow attachment");
    const auto bloom = planner.before(graph, graph.passes[2].uses);
    const auto hdr = std::ranges::find(bloom, "hdr_scene", &Barrier::resource);
    check(hdr != bloom.end() && hdr->source == Scope{color_output, color_write} &&
          hdr->destination == Scope{compute, sampled_read}, "Bloom must wait for HDR attachment");
    const auto next = planner.before(graph, graph.passes[0].uses);
    check(next.size() == 1 && (next.front().source.stages & fragment) && next.front().oldLayout == Layout::sampled,
          "Next frame must wait for shadow readers");
}

void sceneSettings() {
    const test::TestDirectory directory("vsb pbr");
    const auto source = directory.path / "source.vsb.toml";
    test::write(source, R"([scene]
name = "PBR scene"
[environment]
mode = "hdr"
hdr = "recorded studio.hdr"
intensity = 0.75
[post_processing]
exposure = 1.5
bloom_threshold = 2.0
bloom_knee = 0.4
bloom_intensity = 0.3
[[entity]]
id = "mesh"
mesh = "asset.gltf"
material = { base_color = [0.5, 1, 0.2, 1], metallic = 0.8, emissive = [0, 3, 0] }
[[entity]]
id = "sun"
light = { casts_shadow = true, shadow_bias = 0.002, normal_bias = 0.03 }
)");
    auto document = load_scene(source);
    check(document->renderSettings.hdr == "recorded studio.hdr" && document->renderSettings.exposure == 1.5f,
          "HDR and exposure parsing");
    const auto initial = document->scene.entity("mesh").mesh->material;
    check(initial.metallic == 0.8f && !initial.roughness && initial.emissive->y == 3, "PBR factor inheritance");
    check(document->scene.entity("sun").light->castsShadow, "Shadow settings parsing");
    auto& bus = document->commands;
    auto edited = initial;
    edited.roughness = 0.25f;
    MeshEdit patch;
    patch.material = edited;
    bus.preview(PreviewSource::inspector, SetMesh{"mesh", patch});
    patch.material->roughness = 0.6f;
    bus.preview(PreviewSource::inspector, SetMesh{"mesh", patch});
    bus.finishPreview(PreviewSource::inspector);
    check(bus.undoDepth() == 1 && document->scene.entity("mesh").mesh->material.roughness == 0.6f, "Grouped material gesture");

    const auto original = document->renderSettings;
    auto post = original;
    post.exposure = 2.0f;
    bus.preview(PreviewSource::inspector, post);
    post.bloomIntensity = 0.0f;
    bus.preview(PreviewSource::inspector, post);
    bus.finishPreview(PreviewSource::inspector);
    check(bus.undoDepth() == 2 && bus.undo() && document->renderSettings == original, "Undo render settings");
    check(bus.undo() && document->scene.entity("mesh").mesh->material == initial && !bus.dirty_since_save(), "Undo material");
    check(bus.redo() && bus.redo() && document->renderSettings == post && bus.dirty_since_save(), "Redo mixed history");

    auto play = PlaySession::copy(document.get());
    check(play->renderSettings == post && !play->commands.dirty_since_save(), "Play copies values into a separate document");
    play->commands.preview(PreviewSource::inspector, original);
    play->commands.finishPreview(PreviewSource::inspector);
    check(document->renderSettings == post && bus.undoDepth() == 2, "Temporary settings altered Edit");

    const auto output = directory.path / "saved.vsb.toml";
    save_scene(*document, output);
    auto reload = load_scene(output);
    check(reload->renderSettings == post && reload->scene.entity("mesh") == document->scene.entity("mesh"),
          "PBR scene round-trip");
}

void manifestDepth() {
    const test::TestDirectory directory("vsb depth");
    const auto file = directory.path / "pipeline.toml";
    test::write(file, R"([scene]
name = "Map"
resolution = [31, 17]
[resources]
shadow_map = { format = "d32f", extent = [2048, 1024] }
[meshes]
mesh = { path = "mesh.gltf" }
[[pass]]
name = "shadow"
type = "graphics"
vertex = "shadow.vert"
fragment = "shadow.frag"
mesh = "mesh"
depth_target = "shadow_map"
outputs = []
[[pass]]
name = "tone"
type = "compute"
shader = "sample.comp"
inputs = ["shadow_map"]
outputs = ["final"]
accesses = { shadow_map = ["sampled_read"] }
)");
    const auto manifest = readManifest(file);
    check(manifest.resources.at("shadow_map").extent == std::array<std::uint32_t, 2>{2048, 1024}, "Fixed shadow size");
    check(manifest.passes.front().outputs.empty() && manifest.graph.resources.at("shadow_map").kind == rg::Kind::depth,
          "Named depth-only pass");
}
}

int main() try {
    lightSpace();
    graphBarriers();
    sceneSettings();
    manifestDepth();
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
