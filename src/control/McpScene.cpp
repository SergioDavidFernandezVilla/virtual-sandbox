#include "control/McpScene.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace vsb::mcp_wire {
using nlohmann::json;

json sceneTool() {
    return json::parse(R"({
        "name":"scene_command",
        "description":"Edit ECS entities atomically. Send undo, redo or save alone.",
        "inputSchema":{"type":"object","required":["ops"],"additionalProperties":false,"properties":{
            "ops":{"type":"array","minItems":1,"items":{"type":"object","required":["op"],"additionalProperties":false,
                "properties":{
                    "op":{"enum":["create","delete","reparent","set_transform","set_metadata","set_mesh","set_neural_sdf","set_light","undo","redo","save"]},
                    "id":{"type":"string"},"name":{"type":"string"},"parent":{"type":"string"},
                    "keep_world":{"type":"boolean"},"path":{"type":"string"},
                    "pos":{"$ref":"#/$defs/vec3"},"rot":{"$ref":"#/$defs/vec3"},"scale":{"$ref":"#/$defs/vec3"},
                    "neural_sdf":{"type":["object","null"]},"mesh":{"type":["string","null"]},"visible":{"type":"boolean"},
                    "color":{"type":"array","items":{"type":"number"},"minItems":4,"maxItems":4},
                    "light":{"type":["object","null"],"additionalProperties":false,"properties":{
                        "type":{"enum":["directional","point"]},"color":{"$ref":"#/$defs/vec3"},
                        "intensity":{"type":"number"},"range":{"type":"number"}
                    }}
                }
            }}
        },"$defs":{"vec3":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3}}}
    })");
}

namespace {
void checkKeys(const json& value, std::initializer_list<std::string_view> allowed) {
    if (!value.is_object())
        throw std::invalid_argument("Expected a scene operation object");
    for (auto it = value.begin(); it != value.end(); ++it)
        if (std::ranges::find(allowed, it.key()) == allowed.end())
            throw std::invalid_argument("Unknown scene argument '" + it.key() + "'");
}

float number(const json& value) {
    if (value.is_number()) {
        const auto result = value.get<double>();
        if (std::isfinite(result) && std::abs(result) <= std::numeric_limits<float>::max())
            return static_cast<float>(result);
    }
    throw std::invalid_argument("Expected a finite scene number");
}

template<class T>
T read(const json& field) {
    if constexpr (std::is_same_v<T, bool>) {
        if (field.is_boolean())
            return field.get<bool>();
    } else if constexpr (std::is_same_v<T, std::string>) {
        if (field.is_string()) {
            auto result = field.get<std::string>();
            if (result.find('\0') == std::string::npos)
                return result;
        }
    } else {
        if (field.is_array() && field.size() == static_cast<std::size_t>(T::length())) {
            T result{};
            for (glm::length_t i = 0; i < T::length(); ++i)
                result[i] = number(field[static_cast<std::size_t>(i)]);
            return result;
        }
    }
    throw std::invalid_argument("Invalid scene argument type");
}

template<>
float read<float>(const json& field) { return number(field); }

template<class T>
std::optional<T> optional(const json& object, const char* key) {
    if (const auto it = object.find(key); it != object.end())
        return read<T>(*it);
    return {};
}

std::string required(const json& object, const char* key) {
    auto value = optional<std::string>(object, key);
    if (!value || value->empty())
        throw std::invalid_argument(std::string("Expected a nonempty ") + key);
    return std::move(*value);
}

NeuralSdfComponent readSurface(const json& fields) {
    checkKeys(fields, {"model","max_steps","hit_epsilon","step_relaxation","visible","cast_shadows",
                       "ao","base_color","metallic","roughness","emissive"});
    NeuralSdfComponent n;
    n.model = required(fields,"model");
    if (fields.contains("max_steps")) {
        const auto count = number(fields["max_steps"]);
        if (!(count>=1 && count<=512 && count==std::floor(count)))
            throw std::invalid_argument("Invalid max_steps");
        n.maxSteps = static_cast<int>(count);
    }
    n.epsilon = optional<float>(fields,"hit_epsilon").value_or(n.epsilon);
    n.relaxation = optional<float>(fields,"step_relaxation").value_or(n.relaxation);
    n.visible = optional<bool>(fields,"visible").value_or(true);
    n.shadows = optional<bool>(fields,"cast_shadows").value_or(true);
    n.ao = optional<float>(fields,"ao").value_or(1);
    n.material.baseColor = optional<glm::vec4>(fields,"base_color");
    n.material.emissive = optional<glm::vec3>(fields,"emissive");
    n.material.metallic = optional<float>(fields,"metallic");
    n.material.roughness = optional<float>(fields,"roughness");
    return n;
}

LightEdit lightEdit(const json& fields) {
    checkKeys(fields, {"type", "color", "intensity", "range"});
    LightEdit edit;
    if (const auto type = optional<std::string>(fields, "type")) {
        if (*type != "point" && *type != "directional")
            throw std::invalid_argument("Expected directional or point light");
        edit.type = *type == "point" ? LightComponent::Point : LightComponent::Directional;
    }
    edit.color = optional<glm::vec3>(fields, "color");
    edit.intensity = optional<float>(fields, "intensity");
    edit.range = optional<float>(fields, "range");
    return edit;
}

SceneOp decodeEdit(const json& object, const std::string& op) {
    if (op == "create") {
        checkKeys(object, {"op", "id", "name", "parent", "pos", "rot", "scale", "mesh", "color", "visible", "light", "neural_sdf"});
        SceneEntity value;
        value.identity.id = object.contains("id") ? required(object, "id") : "";
        value.identity.name = optional<std::string>(object, "name").value_or("");
        value.parent = optional<std::string>(object, "parent").value_or("");
        value.transform = {optional<glm::vec3>(object, "pos").value_or(glm::vec3{0}),
            optional<glm::vec3>(object, "rot").value_or(glm::vec3{0}),
            optional<glm::vec3>(object, "scale").value_or(glm::vec3{1})};
        if (object.contains("neural_sdf")) value.neural = readSurface(object.at("neural_sdf"));
        if (object.contains("mesh") && !object["mesh"].is_null())
            value.mesh = MeshComponent{required(object, "mesh"),
                optional<glm::vec4>(object, "color").value_or(glm::vec4{1}),
                optional<bool>(object, "visible").value_or(true)};
        else if (object.contains("color") || object.contains("visible"))
            throw std::invalid_argument("Mesh color and visibility require a mesh");
        if (object.contains("light") && !object["light"].is_null()) {
            const auto edit = lightEdit(object["light"]);
            value.light = LightComponent{edit.type.value_or(LightComponent::Directional),
                edit.color.value_or(glm::vec3{1}), edit.intensity.value_or(1), edit.range.value_or(10)};
        }
        return CreateEntity{std::move(value)};
    }
    auto id = required(object, "id");
    if (op == "delete") {
        checkKeys(object, {"op", "id"});
        return DeleteEntity{std::move(id)};
    }
    if (op == "reparent") {
        checkKeys(object, {"op", "id", "parent", "keep_world"});
        return ReparentEntity{std::move(id), optional<std::string>(object, "parent").value_or(""),
                              optional<bool>(object, "keep_world").value_or(false)};
    }
    if (op == "set_transform") {
        checkKeys(object, {"op", "id", "pos", "rot", "scale"});
        return SetTransform{std::move(id), optional<glm::vec3>(object, "pos"),
                            optional<glm::vec3>(object, "rot"), optional<glm::vec3>(object, "scale")};
    }
    if (op == "set_metadata") {
        checkKeys(object, {"op", "id", "name"});
        return SetMetadata{std::move(id), required(object, "name")};
    }
    if (op == "set_neural_sdf") {
        checkKeys(object, {"op","id","neural_sdf"});
        const auto& fields = object.at("neural_sdf");
        if (fields.is_null()) return SetNeural{id, {}};
        return SetNeural{id, readSurface(fields)};
    }
    if (op == "set_mesh") {
        checkKeys(object, {"op", "id", "mesh", "color", "visible"});
        if (object.contains("mesh") && object["mesh"].is_null()) {
            checkKeys(object, {"op", "id", "mesh"});
            return SetMesh{std::move(id), {}};
        }
        return SetMesh{std::move(id), MeshEdit{optional<std::string>(object, "mesh"),
            optional<glm::vec4>(object, "color"), optional<bool>(object, "visible")}};
    }
    if (op == "set_light") {
        checkKeys(object, {"op", "id", "light"});
        const auto light = object.find("light");
        if (light == object.end())
            throw std::invalid_argument("Expected light settings or null");
        return SetLight{std::move(id), light->is_null() ? std::nullopt : std::optional{lightEdit(*light)}};
    }
    throw std::invalid_argument("Unknown scene operation '" + op + "'");
}

json vectorJson(glm::vec3 value) { return json::array({value.x, value.y, value.z}); }
}

SceneCommand decodeSceneCommand(const json& arguments) {
    checkKeys(arguments, {"ops"});
    const auto ops = arguments.find("ops");
    if (ops == arguments.end() || !ops->is_array() || ops->empty())
        throw std::invalid_argument("Expected a nonempty ops array");
    BatchCommand batch;
    for (const auto& object : *ops) {
        if (!object.is_object())
            throw std::invalid_argument("Expected a scene operation object");
        const auto op = required(object, "op");
        if (op == "undo" || op == "redo" || op == "save") {
            if (ops->size() != 1)
                throw std::invalid_argument("Send " + op + " as the only operation");
            if (op == "save") {
                checkKeys(object, {"op", "path"});
                return SceneSave{optional<std::string>(object, "path")};
            }
            checkKeys(object, {"op"});
            if (op == "undo")
                return SceneUndo{};
            return SceneRedo{};
        }
        batch.push_back(decodeEdit(object, op));
    }
    return batch;
}

json sceneJson(const EcsState& scene) {
    auto entities = json::array();
    for (const auto& item : scene.entities) {
        const auto& e = item.entity;
        entities.push_back({{"id", e.identity.id}, {"name", e.identity.name}, {"parent", e.parent},
            {"pos", vectorJson(e.transform.position)}, {"rot", vectorJson(e.transform.rotation_deg)},
            {"scale", vectorJson(e.transform.scale)}, {"world_pos", vectorJson(item.worldPosition)},
            {"mesh", e.mesh ? e.mesh->mesh : ""}});
        if (const auto& n = e.neural) {
            const auto base = n->material.baseColor.value_or(glm::vec4(1));
            entities.back()["neural_sdf"] = {{"model",n->model},{"max_steps",n->maxSteps},
                {"hit_epsilon",n->epsilon},{"step_relaxation",n->relaxation},{"cast_shadows",n->shadows},
                {"visible",n->visible},{"ao",n->ao},{"base_color",{base.r,base.g,base.b,base.a}},
                {"metallic",n->material.metallic.value_or(0)},{"roughness",n->material.roughness.value_or(.5f)},
                {"emissive",vectorJson(n->material.emissive.value_or(glm::vec3(0)))}};
        }
        if (e.light)
            entities.back()["light"] = {{"intensity",e.light->intensity}, {"range",e.light->range},
                                        {"color",vectorJson(e.light->color)}};
        if (const auto& sprite = e.sprite2D)
            entities.back()["sprite2d"] = {{"kind", shapeNames2D[static_cast<unsigned>(sprite->kind)]},
                {"size", {sprite->size.x, sprite->size.y}},
                {"color", {sprite->color.r, sprite->color.g, sprite->color.b, sprite->color.a}},
                {"uv", {sprite->uv.x, sprite->uv.y, sprite->uv.z, sprite->uv.w}},
                {"texture", sprite->texture}, {"layer", sprite->layer},
                {"z_order", sprite->zOrder}, {"visible", sprite->visible}, {"radius", sprite->radius},
                {"thickness", sprite->thickness}, {"end", {sprite->end.x, sprite->end.y}}};
        if (e.sprite2D && !e.sprite2D->textureFile.empty())
            entities.back()["sprite2d"]["texture_file"] = e.sprite2D->textureFile;
    }
    return {{"path", scene.path}, {"dirty", scene.dirty}, {"undo_depth", scene.undoDepth},
            {"redo_depth", scene.redoDepth}, {"entities", std::move(entities)}};
}
}
