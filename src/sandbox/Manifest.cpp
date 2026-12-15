#include "sandbox/ManifestParsing.hpp"
#include "scene/SceneSerializer.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace vsb {
namespace manifest_detail {
[[noreturn]] void invalid(const toml::node& node, std::string message) {
    const auto& region = node.source();
    throw ExperimentError({region.path ? *region.path : "", region.begin.line, std::move(message)});
}

const toml::node& field(const toml::table& table, std::string_view name) {
    const auto* node = table.get(name);
    if (!node)
        invalid(table, "Missing '" + std::string(name) + "'");
    return *node;
}

const toml::table& table(const toml::node& node) {
    if (const auto* result = node.as_table())
        return *result;
    invalid(node, "Expected a table");
}

const toml::array& array(const toml::node& node) {
    if (const auto* result = node.as_array())
        return *result;
    invalid(node, "Expected an array");
}

std::string string(const toml::node& node) {
    if (const auto value = node.value_exact<std::string>(); value && !value->empty() &&
        value->find('\0') == std::string::npos)
        return *value;
    invalid(node, "Expected a nonempty string");
}

double number(const toml::node& node) {
    const auto value = node.value<double>();
    if (!value || !std::isfinite(*value))
        invalid(node, "Expected a finite number");
    return *value;
}

ParamValue param(const toml::node& node) {
    if (const auto value = node.value_exact<bool>())
        return *value;
    if (const auto value = node.value_exact<std::int64_t>())
        return *value;
    if (const auto* values = node.as_array()) {
        if (values->size() < 2 || values->size() > 4)
            invalid(node, "Expected a vector with 2 to 4 components");
        std::vector<double> result;
        for (const auto& element : *values)
            result.push_back(number(element));
        return result;
    }
    return number(node);
}

std::vector<std::string> names(const toml::node& node) {
    std::vector<std::string> result;
    for (const auto& item : array(node))
        result.push_back(string(item));
    return result;
}

PassSpec readPass(const toml::node& entry, const Manifest& manifest,
                  std::set<std::string>& defined, std::set<std::string>& passNames) {
    const auto& pass = table(entry);
    PassSpec spec;
    spec.line = entry.source().begin.line;
    spec.name = string(field(pass, "name"));
    if (!passNames.insert(spec.name).second)
        invalid(entry, "Duplicate pass '" + spec.name + "'");
    const auto type = string(field(pass, "type"));
    if (type == "graphics")
        spec.graphics = readGraphics(manifest, pass);
    else if (type == "render_2d") {
        spec.graphics = readGraphics2D(pass);
        spec.render2D = true;
    }
    else if (type == "compute") {
        const auto& shader = field(pass, "shader");
        spec.shader = relativeFile(manifest, shader);
        if (spec.shader.extension() != ".comp" && spec.shader.extension() != ".slang")
            invalid(shader, "Expected a relative .comp or .slang shader path");
    } else {
        invalid(entry, "Expected pass type 'compute', 'graphics' or 'render_2d'");
    }
    if (const auto* training = pass.get("training")) {
        spec.training = boolean(*training);
        if (spec.training && (!manifest.neuralSdf || pass.contains("once") || spec.graphics))
            invalid(entry, "Training requires a neural compute pass without once");
    }
    if (const auto* once = pass.get("once"))
        spec.once = boolean(*once);
    if (const auto* workgroup = pass.get("workgroup_size"))
        spec.workgroup = dimensions<3>(*workgroup);
    if (const auto* dispatch = pass.get("dispatch")) {
        if (dispatch->is_string()) {
            const auto name = string(*dispatch);
            if (!name.starts_with("buffer:") || !manifest.buffers.contains(name.substr(7)))
                invalid(*dispatch, "Expected dispatch = \"buffer:<declared name>\"");
            spec.dispatch = name.substr(7);
        } else {
            spec.dispatch = dimensions<3>(*dispatch);
        }
    }
    if (spec.graphics && (pass.contains("dispatch") || spec.workgroup))
        invalid(entry, "Graphics passes do not dispatch workgroups");
    if (const auto* inputs = pass.get("inputs"))
        spec.inputs = names(*inputs);
    if (const auto* after = pass.get("depends_on"))
        spec.after = names(*after);
    spec.outputs = names(field(pass, "outputs"));
    if (spec.outputs.empty() && (!spec.graphics || spec.graphics->depthTarget.empty()))
        invalid(entry, "A pass needs at least one output");
    if (spec.render2D && spec.outputs.size() != 1)
        invalid(entry, "render_2d requires one color output");
    if (spec.render2D || pass.contains("accesses"))
        readAccesses(manifest, pass, spec);
    std::set<std::string> used;
    for (const auto& input : spec.inputs) {
        if ((!defined.contains(input) && !pass.contains("accesses") && !spec.render2D) || !used.insert(input).second)
            invalid(entry, "Input '" + input + "' must be distinct and written by an earlier pass");
    }
    std::set<std::string> written;
    for (const auto& output : spec.outputs) {
        const auto image = manifest.resources.find(output);
        const bool buffer = manifest.buffers.contains(output);
        if (image != manifest.resources.end() && image->second.depth())
            invalid(entry, "Bind depth outputs with depth_target");
        if (spec.graphics && buffer)
            invalid(entry, "Graphics outputs must be color images");
        if ((!buffer && image == manifest.resources.end() && output != "final") || !written.insert(output).second)
            invalid(entry, "Unknown or repeated output '" + output + "'");
        if (used.contains(output) && !buffer && (image == manifest.resources.end() || !image->second.pingPong))
            invalid(entry, "Image read/write in the same pass requires ping_pong");
        if (spec.graphics && used.contains(output))
            invalid(entry, "The graphics color attachment cannot also be a descriptor");
        if (spec.graphics && !spec.graphics->clear && !defined.contains(output) && !pass.contains("accesses") && !spec.render2D)
            invalid(entry, "Graphics LOAD requires a previously initialized color attachment or clear_color");
        defined.insert(output);
    }
    if (spec.graphics && !spec.graphics->depthTarget.empty()) {
        const auto& depth = spec.graphics->depthTarget;
        if (used.contains(depth))
            invalid(entry, "The depth attachment cannot also be a descriptor");
        defined.insert(depth);
    }
    if (!spec.graphics && std::holds_alternative<std::monostate>(spec.dispatch) &&
        std::ranges::all_of(spec.outputs, [&](const std::string& output) { return manifest.buffers.contains(output); }))
        invalid(entry, "A buffer-only pass requires dispatch");
    if (const auto* params = pass.get("params")) {
        for (const auto& [key, value] : table(*params))
            spec.params.emplace(key.str(), param(value));
    }
    return spec;
}
}

std::string displayPath(const std::filesystem::path& path) {
    const auto value = path.generic_u8string();
    return {reinterpret_cast<const char*>(value.data()), value.size()};
}

std::filesystem::path shaderPathFromUtf8(std::string_view text) {
    return std::filesystem::path(std::u8string_view(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

Manifest readManifest(const std::filesystem::path& path, const SceneDocument* sceneDocument) {
    using namespace manifest_detail;
    try {
        const auto doc = toml::parse_file(displayPath(path));
        Manifest manifest;
        manifest.path = path;
        const toml::table empty;
        const auto& scene = sceneDocument ? empty : table(field(doc, "scene"));
        manifest.name = sceneDocument ? sceneDocument->name : string(field(scene, "name"));
        manifest.resolution = sceneDocument ? sceneDocument->resolution : dimensions<2>(field(scene, "resolution"));
        readResources(manifest, doc, scene);
        if (const auto* neural = doc.get("neural_sdf")) {
            manifest.neuralSdf = boolean(*neural);
            if (manifest.neuralSdf) {
                const auto check = [&](const char* key, unsigned count) {
                    const auto it = manifest.buffers.find(key);
                    if (it == manifest.buffers.end() || it->second.stride != 4 ||
                        (count && (it->second.count != count || !it->second.zero)))
                        invalid(*neural, std::string("Invalid neural buffer: ") + key);
                };
                const auto* profile = doc.get("neural_3d");
                manifest.neural3D = profile != nullptr;
                if (profile) {
                    const auto& config = table(*profile);
                    const auto target = string(field(config, "target"));
                    if (target == "gltf")
                        manifest.neuralMesh = relativeFile(manifest, field(config, "mesh"));
                    else if (target != "csg") invalid(*profile, "Expected csg or gltf");
                    check("dataset", 257 * 512 * 4);
                }
                check("weights", 0);
                check("summary", 16);
                check("settings", 4);
                check("moments", manifest.neural3D ? 4040 : 1000);
                check("samples", manifest.neural3D ? 1280 * 160 : 1344 * 80);
                check("partials", manifest.neural3D ? 8080 : 500 * 4);
                check("ranges", 256 * 4);
                const auto fieldImage = manifest.resources.find("field");
                if (fieldImage == manifest.resources.end() || fieldImage->second.format != "r32f" ||
                    fieldImage->second.extent || fieldImage->second.scale != 1 || fieldImage->second.pingPong)
                    invalid(*neural, "Expected a full-resolution r32f field");
            }
        }
        if (const auto* environment = doc.get("pbr_environment")) {
            manifest.pbrEnvironment = boolean(*environment);
            if (manifest.pbrEnvironment && !sceneDocument)
                invalid(*environment, "PBR environment requires a scene");
        }
        if (sceneDocument)
            manifest.camera = sceneDocument->camera;
        std::set<std::string> defined, passNames;
        for (const auto& [name, resource] : manifest.resources) {
            if (resource.pingPong)
                defined.insert(name);
        }
        for (const auto& [name, buffer] : manifest.buffers) {
            if (buffer.zero || !buffer.initFile.empty())
                defined.insert(name);
        }
        for (const auto& [name, texture] : manifest.textures)
            defined.insert(name);
        if (manifest.pbrEnvironment)
            for (const auto* name : environmentBindings)
                defined.insert(name);
        const auto& passes = field(doc, "pass");
        for (const auto& entry : array(passes))
            manifest.passes.push_back(readPass(entry, manifest, defined, passNames));
        for (const auto& pass : manifest.passes)
            if (pass.graphics && (pass.graphics->sceneSource || pass.render2D) && !sceneDocument)
                throw ExperimentError({displayPath(path), pass.line, "Graphics source 'scene' requires a .vsb.toml scene"});
        if (!defined.contains("final"))
            invalid(passes, "At least one pass must write 'final'");
        compileGraph(manifest, sceneDocument);
        if (manifest.neural3D) {
            constexpr std::array order{"objective","forward","backward","reduce","optimizer","advance"};
            if (manifest.graph.order.size() < order.size()) invalid(passes, "Missing training block");
            for (size_t i=0; i<manifest.graph.order.size(); ++i) {
                const auto& pass = manifest.passes[manifest.graph.order[i]];
                // Repeated descriptors must stay bound to the same buffers throughout the submit.
                const auto buffer = [&](const auto& key) { return manifest.buffers.contains(key); };
                if ((i < order.size() && (pass.name != order[i] || pass.graphics || pass.once ||
                     !std::ranges::all_of(pass.inputs, buffer) || !std::ranges::all_of(pass.outputs, buffer))) ||
                    pass.training != (i > 0 && i < order.size()) ||
                    std::find(pass.outputs.begin(),pass.outputs.end(),"dataset") != pass.outputs.end())
                    invalid(passes, "Invalid 3D training sequence or dataset write");
            }
        }
        return manifest;
    } catch (const toml::parse_error& error) {
        throw ExperimentError({displayPath(path), error.source().begin.line,
                               std::string(error.description())});
    }
}
}
