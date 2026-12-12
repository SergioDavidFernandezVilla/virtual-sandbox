#include "sandbox/ManifestParsing.hpp"
#include <limits>

namespace vsb::manifest_detail {
namespace {
float scalar(const toml::node& node) {
    const auto value = number(node);
    if (value < -std::numeric_limits<float>::max() || value > std::numeric_limits<float>::max())
        invalid(node, "Number exceeds float range");
    return static_cast<float>(value);
}

template<std::size_t N>
std::array<float, N> vector(const toml::node& node) {
    const auto& entries = array(node);
    if (entries.size() != N)
        invalid(node, "Expected " + std::to_string(N) + " components");
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i)
        result[i] = scalar(entries[i]);
    return result;
}

glm::vec3 position(const toml::node& node) {
    const auto values = vector<3>(node);
    return {values[0], values[1], values[2]};
}

CameraConfig camera(const toml::node& node) {
    const auto& fields = table(node);
    CameraConfig result;
    if (const auto* mode = fields.get("mode")) {
        const auto value = string(*mode);
        if (value != "orbit" && value != "free")
            invalid(*mode, "Camera mode must be orbit or free");
        result.mode = value == "orbit" ? CameraMode::orbit : CameraMode::free;
    }
    if (const auto* value = fields.get("pos"))
        result.position = position(*value);
    if (const auto* value = fields.get("target"))
        result.target = position(*value);
    if (const auto* value = fields.get("fov"))
        result.fovDegrees = scalar(*value);
    if (const auto* value = fields.get("near"))
        result.nearPlane = scalar(*value);
    if (const auto* value = fields.get("far"))
        result.farPlane = scalar(*value);
    try {
        const Camera checked(result);
        return result;
    } catch (const std::exception& error) {
        invalid(node, error.what());
    }
}

std::uint32_t uint(const toml::node& node) {
    const auto value = node.value_exact<std::int64_t>();
    if (!value || *value <= 0 || *value > std::numeric_limits<std::uint32_t>::max())
        invalid(node, "Expected a positive 32-bit integer");
    return static_cast<std::uint32_t>(*value);
}
}

bool boolean(const toml::node& node) {
    if (const auto value = node.value_exact<bool>())
        return *value;
    invalid(node, "Expected a boolean");
}

std::filesystem::path relativeFile(const Manifest& manifest, const toml::node& node) {
    const auto source = shaderPathFromUtf8(string(node));
    if (source.has_root_path())
        invalid(node, "Expected a path relative to the manifest");
    return (manifest.path.parent_path() / source).lexically_normal();
}

void readResources(Manifest& manifest, const toml::table& doc, const toml::table& scene) {
    if (const auto* settings = scene.get("camera"))
        manifest.camera = camera(*settings);
    if (const auto* resources = doc.get("resources")) {
        for (const auto& [key, node] : table(*resources)) {
            if (key.str() == "final")
                invalid(node, "'final' is reserved for DrawImage");
            const auto& fields = table(node);
            ResourceSpec resource;
            resource.line = node.source().begin.line;
            resource.format = string(field(fields, "format"));
            if (resource.format != "rgba8" && resource.format != "rgba16f" && resource.format != "r32f" && !resource.depth())
                invalid(node, "Image format must be rgba8, rgba16f, r32f or d32f");
            if (const auto* scale = fields.get("scale"))
                resource.scale = number(*scale);
            if (resource.scale <= 0)
                invalid(node, "Image scale must be positive");
            if (const auto* pingPong = fields.get("ping_pong"))
                resource.pingPong = boolean(*pingPong);
            if (const auto* extent = fields.get("extent")) {
                if (fields.contains("scale"))
                    invalid(*extent, "Specify extent or scale");
                resource.extent = dimensions<2>(*extent);
            }
            if (resource.depth() && resource.pingPong)
                invalid(node, "Depth images cannot ping-pong");
            manifest.resources.emplace(key.str(), resource);
        }
    }
    if (const auto* buffers = doc.get("buffers")) {
        for (const auto& [key, node] : table(*buffers)) {
            if (key.str() == "final" || manifest.resources.contains(std::string(key.str())))
                invalid(node, "Resource and buffer names must be distinct");
            const auto& fields = table(node);
            BufferSpec buffer;
            buffer.stride = uint(field(fields, "stride"));
            buffer.line = node.source().begin.line;
            if (const auto* file = fields.get("init_file")) {
                buffer.initFile = relativeFile(manifest, *file);
                buffer.zero = false;
            }
            if (const auto* count = fields.get("count"))
                buffer.count = uint(*count);
            else if (buffer.initFile.empty())
                invalid(node, "Expected count or init_file for buffer");
            if (buffer.stride % 4)
                invalid(node, "Buffer stride must be a multiple of four bytes");
            if (const auto* init = fields.get("init")) {
                const auto value = string(*init);
                if (value != "zero" && value != "none")
                    invalid(*init, "Buffer init must be zero or none");
                buffer.zero = value == "zero";
                if (buffer.zero && !buffer.initFile.empty())
                    invalid(*init, "init = \"zero\" and init_file are mutually exclusive");
            }
            manifest.buffers.emplace(key.str(), buffer);
        }
    }
    if (const auto* textures = doc.get("textures")) {
        for (const auto& [key, node] : table(*textures)) {
            const std::string name(key.str());
            if (name == "final" || manifest.resources.contains(name) || manifest.buffers.contains(name))
                invalid(node, "Texture, image and buffer names must be distinct");
            const auto& fields = table(node);
            TextureSpec spec;
            spec.path = relativeFile(manifest, field(fields, "path"));
            spec.line = node.source().begin.line;
            if (const auto* value = fields.get("srgb"))
                spec.srgb = boolean(*value);
            if (const auto* value = fields.get("mipmaps"))
                spec.mipmaps = boolean(*value);
            if (const auto* value = fields.get("filter")) {
                const auto filter = string(*value);
                if (filter != "linear" && filter != "nearest")
                    invalid(*value, "Texture filter must be linear or nearest");
                spec.linear = filter == "linear";
            }
            if (const auto* value = fields.get("wrap")) {
                const auto wrap = string(*value);
                if (wrap != "repeat" && wrap != "clamp")
                    invalid(*value, "Texture wrap must be repeat or clamp");
                spec.repeat = wrap == "repeat";
            }
            if (const auto* value = fields.get("format")) {
                const auto format = string(*value);
                if (format != "rgba16f" && format != "rgba32f")
                    invalid(*value, "HDR texture format must be rgba16f or rgba32f");
                spec.fullPrecision = format == "rgba32f";
            }
            manifest.textures.emplace(name, std::move(spec));
        }
    }
    if (const auto* meshes = doc.get("meshes")) {
        for (const auto& [key, node] : table(*meshes)) {
            const auto path = relativeFile(manifest, field(table(node), "path"));
            if (path.extension() != ".gltf" && path.extension() != ".glb")
                invalid(node, "Mesh must be a .gltf or .glb file");
            manifest.meshes.emplace(key.str(), path);
        }
    }
}

GraphicsSpec readGraphics(const Manifest& manifest, const toml::table& node) {
    GraphicsSpec result;
    result.vertex = relativeFile(manifest, field(node, "vertex"));
    result.fragment = relativeFile(manifest, field(node, "fragment"));
    if ((result.vertex.extension() != ".vert" && result.vertex.extension() != ".slang") ||
        (result.fragment.extension() != ".frag" && result.fragment.extension() != ".slang"))
        invalid(node, "Use .vert/.frag for GLSL graphics stages or .slang");
    if (node.contains("sky_vertex") || node.contains("sky_fragment")) {
        result.skyVertex = relativeFile(manifest, field(node, "sky_vertex"));
        result.skyFragment = relativeFile(manifest, field(node, "sky_fragment"));
    }
    if (const auto* source = node.get("source")) {
        if (string(*source) != "scene")
            invalid(*source, "Graphics source must be 'scene'");
        result.sceneSource = true;
    }
    if (const auto* mesh = node.get("mesh"); mesh && !result.sceneSource) {
        result.mesh = string(*mesh);
        if (!manifest.meshes.contains(result.mesh))
            invalid(*mesh, "Unknown mesh '" + result.mesh + "'");
    } else {
        result.sceneSource = true;
    }
    if (const auto* depth = node.get("depth"))
        result.depth = boolean(*depth);
    if (const auto* target = node.get("depth_target")) {
        result.depthTarget = string(*target);
        const auto image = manifest.resources.find(result.depthTarget);
        if (!result.depth || image == manifest.resources.end() || !image->second.depth())
            invalid(*target, "depth_target must name a d32f resource and requires depth testing");
    }
    if (const auto* cull = node.get("cull")) {
        const auto value = string(*cull);
        if (value == "front")
            result.cull = CullMode::front;
        else if (value == "none")
            result.cull = CullMode::none;
        else if (value != "back")
            invalid(*cull, "Cull must be back, front or none");
    }
    if (const auto* clear = node.get("clear_color"))
        result.clear = vector<4>(*clear);
    if (!result.skyVertex.empty() && (!result.sceneSource || !result.depth || !result.clear))
        invalid(node, "Skybox requires a scene pass with clear_color and depth");
    return result;
}

GraphicsSpec readGraphics2D(const toml::table& node) {
    for (const auto* key : {"vertex", "fragment", "shader", "mesh", "source", "depth", "depth_target", "cull", "params", "once"})
        if (const auto* value = node.get(key))
            invalid(*value, "Field is not supported by render_2d");
    GraphicsSpec result;
    result.depth = false;
    result.cull = CullMode::none;
    if (const auto* clear = node.get("clear_color"))
        result.clear = vector<4>(*clear);
    return result;
}
}
