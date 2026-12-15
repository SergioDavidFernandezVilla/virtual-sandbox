#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace vsb {
namespace fs = std::filesystem;
namespace {
[[noreturn]] void invalid(const toml::node& node, const std::string& message) {
    throw SceneFileError(node.source().begin.line, message);
}

const toml::table& table(const toml::node& node) {
    if (const auto* fields = node.as_table())
        return *fields;
    invalid(node, "Expected a table");
}

const toml::array& array(const toml::node& node) {
    if (const auto* values = node.as_array())
        return *values;
    invalid(node, "Expected an array");
}

template<class T>
T field(const toml::table& values, std::string_view name, T fallback) {
    const auto* node = values.get(name);
    if (!node)
        return fallback;
    if (auto value = node->value<T>()) {
        if constexpr (std::is_same_v<T, float>) {
            if (!std::isfinite(*value))
                invalid(*node, "Expected a finite number");
        }
        return *value;
    }
    invalid(*node, "Invalid value for '" + std::string(name) + "'");
}

template<glm::length_t N>
glm::vec<N, float> vector(const toml::table& values, std::string_view name, glm::vec<N, float> fallback) {
    const auto* node = values.get(name);
    if (!node)
        return fallback;
    const auto& entries = array(*node);
    if (entries.size() != N)
        invalid(*node, "Wrong vector size for '" + std::string(name) + "'");
    for (glm::length_t i = 0; i < N; ++i) {
        const auto& component = entries[static_cast<std::size_t>(i)];
        const auto value = component.value<float>();
        if (!value || !std::isfinite(*value))
            invalid(component, "Expected a finite number");
        fallback[i] = *value;
    }
    return fallback;
}

Sprite2DComponent readSprite(const toml::node& node) {
    const auto& fields = table(node);
    const auto kind = field(fields, "kind", std::string{"quad"});
    const auto shape = std::ranges::find(shapeNames2D, kind);
    if (shape == std::end(shapeNames2D))
        invalid(node, "Unknown sprite2d kind '" + kind + "'");
    Sprite2DComponent sprite;
    sprite.kind = static_cast<Shape2D>(shape - std::begin(shapeNames2D));
    sprite.size = vector<2>(fields, "size", sprite.size);
    sprite.color = vector<4>(fields, "color", sprite.color);
    sprite.uv = vector<4>(fields, "uv", sprite.uv);
    sprite.texture = field(fields, "texture", sprite.texture);
    sprite.textureFile = field(fields, "texture_file", sprite.textureFile);
    if (!sprite.textureFile.empty() && (!sprite.texture.empty() || pathFromText(sprite.textureFile).has_root_path()))
        invalid(node, "texture_file must be relative and cannot be combined with texture");
    sprite.layer = field(fields, "layer", sprite.layer);
    sprite.zOrder = field(fields, "z_order", sprite.zOrder);
    sprite.visible = field(fields, "visible", sprite.visible);
    sprite.radius = field(fields, "radius", sprite.radius);
    sprite.thickness = field(fields, "thickness", sprite.thickness);
    sprite.end = vector<2>(fields, "end", sprite.end);
    if (sprite.size.x <= 0 || sprite.size.y <= 0 || sprite.radius < 0 || sprite.thickness <= 0 ||
        sprite.color.a < 0 || sprite.color.a > 1 || (sprite.kind == Shape2D::line && sprite.end == glm::vec2{0}))
        invalid(node, "Invalid sprite2d size, radius, thickness, line endpoint or alpha");
    if ((sprite.kind == Shape2D::heatmap && sprite.binding().empty()) ||
        (!sprite.binding().empty() && sprite.kind != Shape2D::heatmap && sprite.kind != Shape2D::quad))
        invalid(node, "heatmap requires a texture, quad accepts one, and SDF shapes are untextured");
    return sprite;
}

SceneEntity readEntity(const toml::node& node) {
    const auto& fields = table(node);
    SceneEntity entity;
    entity.identity.id = field(fields, "id", std::string{});
    if (entity.identity.id.empty())
        invalid(node, "Entity requires a nonempty id");
    entity.identity.name = field(fields, "name", entity.identity.id);
    entity.parent = field(fields, "parent", std::string{});
    entity.transform.position = vector<3>(fields, "pos", {0, 0, 0});
    entity.transform.rotation_deg = vector<3>(fields, "rot", {0, 0, 0});
    entity.transform.scale = vector<3>(fields, "scale", {1, 1, 1});
    if (fields.contains("mesh"))
        entity.mesh = MeshComponent{field(fields, "mesh", std::string{}), vector<4>(fields, "color", glm::vec4{1}),
                                    field(fields, "visible", true)};
    if (const auto* neural = fields.get("neural_sdf")) {
        const auto& t = table(*neural);
        auto& n = entity.neural.emplace();
        n.model = field(t, "model", std::string{});
        n.maxSteps = field(t, "max_steps", 64);
        n.epsilon = field(t, "hit_epsilon", n.epsilon);
        n.relaxation = field(t, "step_relaxation", n.relaxation);
        n.shadows = field(t, "cast_shadows", true);
        n.visible = field(t, "visible", true);
    }
    if (const auto* material = fields.get("material")) {
        if (!entity.mesh && !entity.neural)
            invalid(*material, "Material requires a mesh");
        const auto& properties = table(*material);
        if (entity.neural) entity.neural->ao = field(properties, "ao", 1.f);
        auto& pbr = entity.neural ? entity.neural->material : entity.mesh->material;
        if (properties.contains("base_color"))
            pbr.baseColor = vector<4>(properties, "base_color", glm::vec4(1));
        if (properties.contains("metallic"))
            pbr.metallic = field(properties, "metallic", 1.0f);
        if (properties.contains("roughness"))
            pbr.roughness = field(properties, "roughness", 1.0f);
        if (properties.contains("emissive"))
            pbr.emissive = vector<3>(properties, "emissive", glm::vec3(0));
        try { validatePbrMaterial(pbr); }
        catch (const std::invalid_argument& error) { invalid(*material, error.what()); }
    }
    if (const auto* light = fields.get("light")) {
        const auto& properties = table(*light);
        const auto type = field(properties, "type", std::string{"directional"});
        if (type != "directional" && type != "point")
            invalid(*light, "Light type must be directional or point");
        entity.light = LightComponent{type == "point" ? LightComponent::Point : LightComponent::Directional,
            vector<3>(properties, "color", glm::vec3{1}), field(properties, "intensity", 1.0f),
            field(properties, "range", 10.0f), field(properties, "casts_shadow", false),
            field(properties, "shadow_bias", 0.001f), field(properties, "normal_bias", 0.02f)};
    }
    if (const auto* sprite = fields.get("sprite2d"))
        entity.sprite2D = readSprite(*sprite);
    return entity;
}

void loadEntities(Scene& scene, const toml::array& entries) {
    struct Row {
        SceneEntity value;
        const toml::node* node;
        std::vector<std::size_t> children;
    };
    std::unordered_map<std::string, std::size_t> index;
    std::vector<Row> rows;
    for (const auto& node : entries) {
        auto value = readEntity(node);
        if (!index.emplace(value.identity.id, rows.size()).second)
            invalid(node, "Duplicate entity '" + value.identity.id + "'");
        rows.push_back({std::move(value), &node, {}});
    }
    std::vector<std::size_t> ready;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        if (row.value.parent.empty()) {
            ready.push_back(i);
            continue;
        }
        const auto parent = index.find(row.value.parent);
        if (parent == index.end())
            invalid(*row.node, "Unknown parent '" + row.value.parent + "'");
        rows[parent->second].children.push_back(i);
    }
    for (std::size_t i = 0; i < ready.size(); ++i) {
        const auto& row = rows[ready[i]];
        try {
            scene.insert(row.value);
        } catch (const std::invalid_argument& error) {
            invalid(*row.node, error.what());
        }
        ready.insert(ready.end(), row.children.begin(), row.children.end());
    }
    if (ready.size() != rows.size()) {
        for (const auto& row : rows)
            if (!scene.contains(row.value.identity.id))
                invalid(*row.node, "Entity hierarchy contains a cycle");
    }
}
}

static std::string lowerSuffix(std::string text) {
    for (auto& ch : text)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch + ('a' - 'A'));
    return text;
}

bool isScenePath(const fs::path& path) { return lowerSuffix(pathText(path.filename())).ends_with(".vsb.toml"); }

bool isMeshPath(std::string_view text) {
    const auto value = lowerSuffix(std::string(text));
    return value.ends_with(".gltf") || value.ends_with(".glb");
}

std::unique_ptr<SceneDocument> load_scene(const fs::path& path) {
    try {
        auto doc = toml::parse_file(pathText(path));
        const auto* settings = doc.get_as<toml::table>("scene");
        if (!settings)
            invalid(doc, "Missing [scene] table");
        auto result = std::make_unique<SceneDocument>();
        result->path = result->source = path;
        auto& render = result->renderSettings;
        if (const auto* environment = doc.get("environment")) {
            const auto& values = table(*environment);
            const auto mode = field(values, "mode", std::string{"procedural"});
            render.hdr = field(values, "hdr", std::string{});
            if ((mode != "procedural" && mode != "hdr") || ((mode == "hdr") != !render.hdr.empty()))
                invalid(*environment, "Expected procedural mode or hdr mode with an HDR path");
            render.environmentIntensity = field(values, "intensity", render.environmentIntensity);
        }
        if (const auto* post = doc.get("post_processing")) {
            const auto& values = table(*post);
            render.exposure = field(values, "exposure", render.exposure);
            render.bloomThreshold = field(values, "bloom_threshold", render.bloomThreshold);
            render.bloomKnee = field(values, "bloom_knee", render.bloomKnee);
            render.bloomIntensity = field(values, "bloom_intensity", render.bloomIntensity);
        }
        try { validateRenderSettings(render); }
        catch (const std::invalid_argument& error) { invalid(doc, error.what()); }
        result->name = field(*settings, "name", std::string{});
        if (result->name.empty())
            invalid(*settings, "Scene requires a name");
        if (const auto* node = settings->get("resolution")) {
            const auto& size = array(*node);
            if (size.size() != 2)
                invalid(*node, "Resolution requires two dimensions");
            for (std::size_t i = 0; i < 2; ++i) {
                const auto value = size[i].value_exact<std::int64_t>();
                if (!value || *value <= 0 || *value > std::numeric_limits<int>::max())
                    invalid(size[i], "Expected a positive dimension");
                result->resolution[i] = static_cast<unsigned>(*value);
            }
        }
        if (const auto* node = settings->get("camera")) {
            const auto& camera = table(*node);
            auto& config = result->camera;
            const auto mode = field(camera, "mode", std::string{"orbit"});
            if (mode != "free" && mode != "orbit")
                invalid(*node, "Camera mode must be orbit or free");
            config.mode = mode == "free" ? CameraMode::free : CameraMode::orbit;
            config.position = vector<3>(camera, "pos", config.position);
            config.target = vector<3>(camera, "target", config.target);
            config.fovDegrees = field(camera, "fov", config.fovDegrees);
            config.nearPlane = field(camera, "near", config.nearPlane);
            config.farPlane = field(camera, "far", config.farPlane);
            try { (void)Camera(config); }
            catch (const std::exception& error) { invalid(*node, error.what()); }
        }
        if (const auto* node = settings->get("camera2d")) {
            const auto& camera = table(*node);
            result->camera2D.pos = vector<2>(camera, "pos", {0, 0});
            result->camera2D.zoom = field(camera, "zoom", 1.0f);
            if (result->camera2D.zoom <= 0)
                invalid(*node, "camera2d zoom must be positive");
        }
        if (const auto* pipeline = settings->get("pipeline")) {
            const auto relative = pathFromText(field(*settings, "pipeline", std::string{}));
            if (relative.empty() || relative.has_root_path() || isScenePath(relative))
                invalid(*pipeline, "Pipeline must be a relative experiment TOML");
            result->pipeline = (path.parent_path() / relative).lexically_normal();
        }
        if (const auto* entities = doc.get("entity"))
            loadEntities(result->scene, array(*entities));
        result->scene.update_world_transforms();
        if (result->pipeline.empty()) {
            doc.erase("scene");
            doc.erase("entity");
            std::ostringstream data;
            data << doc;
            result->inlinePipeline = data.str();
        }
        return result;
    } catch (const toml::parse_error& error) {
        throw SceneFileError(error.source().begin.line, std::string(error.description()));
    }
}
}
