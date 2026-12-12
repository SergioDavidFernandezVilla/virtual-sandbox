#include "sandbox/ManifestParsing.hpp"
#include "scene/SceneSerializer.hpp"
#include <algorithm>
#include <set>

namespace vsb::manifest_detail {
namespace {
bool contains(const std::vector<std::string>& list, const std::string& value) {
    return std::ranges::find(list, value) != list.end();
}

rg::Pass accessPlan(const Manifest& manifest, const PassSpec& pass) {
    const auto shaderStages = pass.render2D ? rg::fragment : pass.graphics ? rg::vertex | rg::fragment : rg::compute;
    rg::Pass result{pass.name, pass.render2D ? "render_2d" : pass.graphics ? "graphics" : "compute", {}, pass.after};
    for (const auto& input : pass.inputs) {
        const auto image = manifest.resources.find(input);
        if (image != manifest.resources.end() && image->second.depth() && !contains(pass.sampled, input))
            throw ExperimentError({displayPath(manifest.path), pass.line, "Depth input requires sampled_read"});
        const bool sampled = contains(pass.sampled, input) || manifest.textures.contains(input) ||
            (manifest.pbrEnvironment && std::ranges::find(environmentBindings, input) != environmentBindings.end());
        result.uses.push_back({input, sampled ? rg::Use::sampled_read : rg::Use::storage_read, shaderStages});
    }
    for (const auto& output : pass.outputs) {
        const bool alternate = !pass.graphics && contains(pass.inputs, output) && manifest.resources.contains(output);
        result.uses.push_back({output, pass.graphics ? rg::Use::color_write : rg::Use::storage_write,
                               pass.graphics ? 0u : shaderStages, pass.graphics && !pass.graphics->clear,
                               alternate, pass.render2D});
    }
    if (pass.graphics && pass.graphics->depth)
        result.uses.push_back({depthResource(pass), rg::Use::depth_write});
    if (pass.render2D)
        result.uses.push_back({instanceResource(pass), rg::Use::storage_read, rg::vertex});
    return result;
}
}

void readAccesses(const Manifest& manifest, const toml::table& node, PassSpec& pass) {
    if (pass.render2D)
        pass.sampled = pass.inputs;
    if (const auto* entries = node.get("accesses")) {
        for (const auto& [key, entry] : table(*entries)) {
            const std::string name(key.str());
            const bool input = contains(pass.inputs, name);
            const bool output = contains(pass.outputs, name);
            std::set<std::string> uses;
            for (const auto& item : array(entry))
                if (!uses.insert(string(item)).second)
                    invalid(item, "Duplicate access for '" + name + "'");
            const bool sampled = pass.render2D || manifest.textures.contains(name) || uses.contains("sampled_read");
            std::set<std::string> expected;
            if (input)
                expected.insert(sampled ? "sampled_read" : "storage_read");
            if (output)
                expected.insert(pass.graphics ? "color_write" : "storage_write");
            if (expected.empty() || uses != expected)
                invalid(entry, "Accesses must match the work declared for '" + name + "'");
            if (input && sampled && !pass.render2D)
                pass.sampled.push_back(name);
        }
    }
}

void compileGraph(Manifest& manifest, const SceneDocument* scene) {
    auto& graph = manifest.graph;
    const auto add = [&](const std::string& key, rg::Resource resource, std::uint32_t line) {
        if (key.starts_with('@') || !graph.resources.emplace(key, resource).second)
            throw ExperimentError({displayPath(manifest.path), line, "Reserved or duplicate graph resource '" + key + "'"});
    };
    add("final", {rg::Kind::image}, 0);
    for (const auto& [key, image] : manifest.resources)
        add(key, {image.depth() ? rg::Kind::depth : rg::Kind::image, image.pingPong ? rg::Lifetime::persistent : rg::Lifetime::transient,
                  image.pingPong, image.pingPong}, image.line);
    for (const auto& [key, buffer] : manifest.buffers)
        add(key, {rg::Kind::buffer, rg::Lifetime::persistent, buffer.zero || !buffer.initFile.empty()}, buffer.line);
    for (const auto& [key, texture] : manifest.textures)
        add(key, {rg::Kind::image, rg::Lifetime::external, true}, texture.line);
    if (manifest.pbrEnvironment)
        for (const auto* name : environmentBindings)
            add(name, {rg::Kind::image, rg::Lifetime::external, true}, 0);
    for (const auto& pass : manifest.passes) {
        if (pass.graphics && pass.graphics->depth && pass.graphics->depthTarget.empty())
            graph.resources.emplace(depthResource(pass), rg::Resource{rg::Kind::depth});
        if (pass.render2D)
            graph.resources.emplace(instanceResource(pass), rg::Resource{rg::Kind::buffer, rg::Lifetime::external, true});
        if (pass.once)
            for (const auto& name : pass.outputs)
                graph.resources.at(name).lifetime = rg::Lifetime::persistent;
        graph.passes.push_back(accessPlan(manifest, pass));
    }
    try {
        graph.compile();
    } catch (const rg::Error& error) {
        const auto pass = std::ranges::find(manifest.passes, error.pass, &PassSpec::name);
        throw ExperimentError({displayPath(manifest.path), pass == manifest.passes.end() ? 0u : pass->line,
                               error.what(), error.code, error.pass, error.resource});
    }
    if (scene) {
        for (const auto& pass : manifest.passes) {
            if (!pass.render2D)
                continue;
            for (const auto& id : scene->scene.orderedIds()) {
                const auto sprite = scene->scene.entity(id).sprite2D;
                if (sprite && !sprite->texture.empty() && !contains(pass.inputs, sprite->texture))
                    throw ExperimentError({displayPath(manifest.path), pass.line,
                        "Entity '" + id + "' samples '" + sprite->texture + "' which is absent from inputs",
                        "graph_unknown_resource", pass.name});
            }
        }
    }
}
}
