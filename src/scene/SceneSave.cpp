#include "scene/SceneSerializer.hpp"
#include "core/PathText.hpp"
#include <toml++/toml.hpp>
#include <chrono>
#include <fstream>

namespace vsb {
namespace fs = std::filesystem;
namespace {
template<glm::length_t N>
void writeVector(toml::table& table, std::string_view key, const glm::vec<N, float>& value,
                 const glm::vec<N, float>& fallback) {
    if (value == fallback)
        return;
    toml::array data;
    for (glm::length_t i = 0; i < N; ++i)
        data.push_back(value[i]);
    table.insert(key, std::move(data));
}

std::string relativeAsset(const fs::path& file, const fs::path& target) {
    const auto path = fs::absolute(file).lexically_normal().lexically_relative(target);
    if (path.empty())
        throw std::runtime_error("Cannot express asset path relative to the destination");
    return pathText(path);
}

void rebase(toml::table& table, std::string_view field, const fs::path& source, const fs::path& target) {
    if (const auto old = table[field].value<std::string>())
        table.insert_or_assign(field, relativeAsset(source / pathFromText(*old), target));
}

void rebasePipeline(toml::table& doc, const fs::path& source, const fs::path& target) {
    for (const auto* name : {"meshes", "textures", "buffers"})
        if (auto* resources = doc.get_as<toml::table>(name))
            for (auto&& [key, resource] : *resources) {
                (void)key;
                if (auto* spec = resource.as_table())
                    rebase(*spec, std::string_view(name) == "buffers" ? "init_file" : "path", source, target);
            }
    if (auto* passes = doc.get_as<toml::array>("pass"))
        for (auto& pass : *passes)
            if (auto* spec = pass.as_table())
                for (const auto* field : {"shader", "vertex", "fragment", "sky_vertex", "sky_fragment"})
                    rebase(*spec, field, source, target);
}

toml::table writeEntity(const SceneEntity& entity, const fs::path& source, const fs::path& target) {
    toml::table data{{"id", entity.identity.id}};
    if (entity.identity.name != entity.identity.id)
        data.insert("name", entity.identity.name);
    if (!entity.parent.empty())
        data.insert("parent", entity.parent);
    writeVector(data, "pos", entity.transform.position, glm::vec3{0});
    writeVector(data, "rot", entity.transform.rotation_deg, glm::vec3{0});
    writeVector(data, "scale", entity.transform.scale, glm::vec3{1});
    if (const auto& mesh = entity.mesh) {
        const auto path = pathFromText(mesh->mesh);
        data.insert("mesh", isMeshPath(mesh->mesh) && !path.has_root_path() && source != target ?
            relativeAsset(source / path, target) : mesh->mesh);
        writeVector(data, "color", mesh->base_color, glm::vec4{1});
        if (!mesh->visible)
            data.insert("visible", false);
    }
    if (const auto& n = entity.neural) {
        auto path = pathFromText(n->model);
        toml::table fields{{"model", !path.has_root_path() && source != target ?
            relativeAsset(source / path, target) : n->model}, {"max_steps", n->maxSteps},
            {"hit_epsilon", n->epsilon}, {"step_relaxation", n->relaxation},
            {"cast_shadows", n->shadows}, {"visible", n->visible}};
        fields.is_inline(true);
        data.insert("neural_sdf", std::move(fields));
    }
    if (entity.mesh || entity.neural) {
        const auto& pbr = entity.neural ? entity.neural->material : entity.mesh->material;
        toml::table material;
        if (entity.neural) material.insert("ao", entity.neural->ao);
        if (pbr.baseColor)
            writeVector(material, "base_color", *pbr.baseColor, glm::vec4(-1));
        if (pbr.metallic)
            material.insert("metallic", *pbr.metallic);
        if (pbr.roughness)
            material.insert("roughness", *pbr.roughness);
        if (pbr.emissive)
            writeVector(material, "emissive", *pbr.emissive, glm::vec3(-1));
        if (!material.empty()) {
            material.is_inline(true);
            data.insert("material", std::move(material));
        }
    }
    if (const auto& light = entity.light) {
        toml::table fields;
        if (light->type == LightComponent::Point)
            fields.insert("type", "point");
        writeVector(fields, "color", light->color, glm::vec3{1});
        if (light->intensity != 1.0f)
            fields.insert("intensity", light->intensity);
        if (light->range != 10.0f)
            fields.insert("range", light->range);
        const LightComponent defaults;
        if (light->castsShadow) fields.insert("casts_shadow", true);
        if (light->shadowBias != defaults.shadowBias) fields.insert("shadow_bias", light->shadowBias);
        if (light->normalBias != defaults.normalBias) fields.insert("normal_bias", light->normalBias);
        fields.is_inline(true);
        data.insert("light", std::move(fields));
    }
    if (const auto& sprite = entity.sprite2D) {
        toml::table fields{{"kind", shapeNames2D[static_cast<unsigned>(sprite->kind)]}};
        const Sprite2DComponent defaults;
        writeVector(fields, "size", sprite->size, defaults.size);
        writeVector(fields, "color", sprite->color, defaults.color);
        writeVector(fields, "uv", sprite->uv, defaults.uv);
        writeVector(fields, "end", sprite->end, defaults.end);
        if (!sprite->textureFile.empty())
            fields.insert("texture_file", source == target ? sprite->textureFile :
                relativeAsset(source / pathFromText(sprite->textureFile), target));
        if (!sprite->texture.empty()) fields.insert("texture", sprite->texture);
        if (sprite->layer != 0) fields.insert("layer", sprite->layer);
        if (sprite->zOrder != 0) fields.insert("z_order", sprite->zOrder);
        if (!sprite->visible) fields.insert("visible", false);
        if (sprite->radius != defaults.radius) fields.insert("radius", sprite->radius);
        if (sprite->thickness != defaults.thickness) fields.insert("thickness", sprite->thickness);
        fields.is_inline(true);
        data.insert("sprite2d", std::move(fields));
    }
    return data;
}
}

void save_scene(SceneDocument& document, const fs::path& path) {
    if (!isScenePath(path) || path.filename() == "project.vsb.toml")
        throw std::invalid_argument("Expected a scene destination ending in .vsb.toml");
    document.commands.cancelPreview();
    auto destination = fs::absolute(path).lexically_normal();
    const auto target = destination.parent_path();
    const auto source = fs::absolute(document.source).lexically_normal().parent_path();
    toml::table doc;
    if (document.pipeline.empty()) {
        doc = fs::is_regular_file(document.source) ? toml::parse_file(pathText(document.source)) :
              toml::parse(document.inlinePipeline);
        doc.erase("scene");
        doc.erase("entity");
    }
    if (source != target)
        rebasePipeline(doc, source, target);
    toml::table scene{{"name", document.name}};
    if (document.resolution != std::array<unsigned, 2>{1280, 720})
        scene.insert("resolution", toml::array{document.resolution[0], document.resolution[1]});
    if (!document.pipeline.empty())
        scene.insert("pipeline", relativeAsset(document.pipeline, target));
    const CameraConfig defaults;
    toml::table camera;
    const auto& config = document.camera;
    if (config.mode != defaults.mode)
        camera.insert("mode", "free");
    writeVector(camera, "pos", config.position, defaults.position);
    writeVector(camera, "target", config.target, defaults.target);
    if (config.fovDegrees != defaults.fovDegrees)
        camera.insert("fov", config.fovDegrees);
    if (config.nearPlane != defaults.nearPlane)
        camera.insert("near", config.nearPlane);
    if (config.farPlane != defaults.farPlane)
        camera.insert("far", config.farPlane);
    if (!camera.empty())
        scene.insert("camera", std::move(camera));
    toml::table camera2D;
    writeVector(camera2D, "pos", document.camera2D.pos, glm::vec2{0});
    if (document.camera2D.zoom != 1.0f)
        camera2D.insert("zoom", document.camera2D.zoom);
    if (!camera2D.empty())
        scene.insert("camera2d", std::move(camera2D));
    doc.insert("scene", std::move(scene));
    doc.erase("environment");
    doc.erase("post_processing");
    const auto& render = document.renderSettings;
    const RenderSettings renderDefaults;
    if (!render.hdr.empty() || render.environmentIntensity != renderDefaults.environmentIntensity) {
        toml::table environment{{"mode", render.hdr.empty() ? "procedural" : "hdr"},
                                {"intensity", render.environmentIntensity}};
        if (!render.hdr.empty())
            environment.insert("hdr", source == target ? render.hdr : relativeAsset(source / pathFromText(render.hdr), target));
        doc.insert("environment", std::move(environment));
    }
    if (render.exposure != renderDefaults.exposure || render.bloomThreshold != renderDefaults.bloomThreshold ||
        render.bloomKnee != renderDefaults.bloomKnee || render.bloomIntensity != renderDefaults.bloomIntensity)
        doc.insert("post_processing", toml::table{{"exposure", render.exposure},
            {"bloom_threshold", render.bloomThreshold}, {"bloom_knee", render.bloomKnee},
            {"bloom_intensity", render.bloomIntensity}});
    toml::array entities;
    for (const auto& id : document.scene.orderedIds())
        entities.push_back(writeEntity(document.scene.entity(id), source, target));
    if (!entities.empty())
        doc.insert("entity", std::move(entities));

    auto temporary = destination;
    temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    try {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << doc << '\n';
        out.close();
        fs::rename(temporary, destination);
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        throw;
    }
    document.path = std::move(destination);
    document.commands.markSaved();
}
}
