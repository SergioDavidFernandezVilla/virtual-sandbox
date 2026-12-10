#include "control/McpScene.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace vsb::mcp_wire {
using nlohmann::json;

json tools() {
    static const auto schemas = [] {
        auto list = json::parse(R"([
{"name":"load_experiment","description":"Load an experiment manifest or a .vsb.toml scene.","inputSchema":{"type":"object","properties":{"path":{"type":"string"}},"required":["path"],"additionalProperties":false}},
{"name":"reload_experiment","description":"Reload shaders and changed assets; preserve compatible parameters.","inputSchema":{"type":"object","properties":{"reload_assets":{"type":"boolean","default":false}},"additionalProperties":false}},
{"name":"get_state","description":"Read the active experiment and optionally its entities.","inputSchema":{"type":"object","properties":{"include_scene":{"type":"boolean","default":false}},"additionalProperties":false}},
{"name":"set_params","description":"Update reflected parameters in one pass.","inputSchema":{"type":"object","properties":{"pass":{"type":"string"},"values":{"type":"object","additionalProperties":{"anyOf":[{"type":"boolean"},{"type":"number"},{"type":"array","items":{"type":"number"},"minItems":2,"maxItems":4}]}}},"required":["pass","values"],"additionalProperties":false}},
{"name":"set_camera","description":"Update the camera pose, FOV or mode.","inputSchema":{"type":"object","properties":{"pos":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},"target":{"type":"array","items":{"type":"number"},"minItems":3,"maxItems":3},"fov":{"type":"number","exclusiveMinimum":0,"exclusiveMaximum":180},"mode":{"enum":["orbit","free"]}},"additionalProperties":false}},
{"name":"step_and_capture","description":"Step frames and optionally save a PNG.","inputSchema":{"type":"object","properties":{"frames":{"type":"integer","minimum":1,"maximum":4294967295,"default":1},"out":{"type":"string"},"reset_sim":{"type":"boolean","default":false}},"additionalProperties":false}},
{"name":"get_gpu_timings","description":"Read the latest GPU frame and 30-frame averages.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}}
])");
        list.push_back(sceneTool());
        return list;
    }();
    return schemas;
}

namespace {
[[noreturn]] void invalid(std::string message) {
    throw std::invalid_argument(std::move(message));
}

void keys(const json& arguments, std::initializer_list<std::string_view> allowed) {
    for (auto it = arguments.begin(); it != arguments.end(); ++it) {
        if (std::find(allowed.begin(), allowed.end(), it.key()) == allowed.end())
            invalid("Unknown argument '" + it.key() + "'");
    }
}

std::string string(const json& arguments, const char* name) {
    const auto field = arguments.find(name);
    if (field == arguments.end() || !field->is_string())
        invalid(std::string("Expected a string for ") + name);
    auto value = field->get<std::string>();
    if (value.empty() || value.find('\0') != std::string::npos)
        invalid(std::string("Invalid value for ") + name);
    return value;
}

float scalar(const json& value, const char* name) {
    if (!value.is_number())
        invalid(std::string("Expected a number for ") + name);
    const double number = value.get<double>();
    if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max())
        invalid(std::string("Number out of range for ") + name);
    return static_cast<float>(number);
}

std::array<float, 3> coordinates(const json& value, const char* name) {
    if (!value.is_array() || value.size() != 3)
        invalid(std::string("Expected three coordinates for ") + name);
    return {scalar(value[0], name), scalar(value[1], name), scalar(value[2], name)};
}

ParamValue parameter(const json& value) {
    if (value.is_boolean())
        return value.get<bool>();
    if (value.is_number_integer()) {
        if (value.is_number_unsigned() && value.get<std::uint64_t>() >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            return {};
        return value.get<std::int64_t>();
    }
    if (value.is_number_float())
        return value.get<double>();
    if (value.is_array() && value.size() >= 2 && value.size() <= 4) {
        std::vector<double> numbers;
        for (const auto& item : value) {
            if (!item.is_number())
                return {};
            numbers.push_back(item.get<double>());
        }
        return numbers;
    }
    return {};
}

json paramJson(const ParamValue& value) {
    return std::visit([](const auto& item) -> json {
        if constexpr (std::is_same_v<std::decay_t<decltype(item)>, std::monostate>)
            return nullptr;
        else
            return item;
    }, value);
}

json cameraJson(const CameraState& camera) {
    return {{"mode", camera.mode}, {"pos", camera.pos}, {"target", camera.target}, {"fov", camera.fov}};
}

double ms(double value) {
    return std::round(value * 1e6) / 1e6;
}

json gpuJson(const GpuFrameTime& timing) {
    auto passes = json::array();
    for (const auto& pass : timing.passes)
        passes.push_back({{"name", pass.name}, {"ms", ms(pass.ms)}});
    return {{"total", ms(timing.total)}, {"passes", std::move(passes)}};
}

struct Encoded {
    json operator()(const ControlError& value) const {
        return {{"status", "error"}, {"message", value.message}};
    }
    json operator()(const LoadResult& value) const {
        auto errors = json::array();
        for (const auto& error : value.errors)
            errors.push_back({{"file", error.file}, {"line", error.line}, {"message", error.message}});
        return {{"status", value.ok ? "ok" : "error"}, {"experiment", value.experiment},
                {"passes", value.passes}, {"shader_errors", std::move(errors)}};
    }
    json operator()(const SceneState& value) const {
        auto passes = json::array();
        for (const auto& pass : value.passes) {
            auto params = json::array();
            for (const auto& param : pass.params)
                params.push_back({{"name", param.name}, {"type", param.type}, {"value", paramJson(param.value)}});
            passes.push_back({{"name", pass.name}, {"params", std::move(params)}});
        }
        auto textures = json::array();
        for (const auto& texture : value.textures)
            textures.push_back({{"name", texture.name}, {"size", texture.size}, {"format", texture.format},
                                {"mipmaps", texture.mipmaps}});
        auto buffers = json::array();
        for (const auto& buffer : value.buffers) {
            json item{{"name", buffer.name}, {"count", buffer.count}, {"stride", buffer.stride}};
            if (!buffer.source.empty())
                item["source"] = buffer.source;
            buffers.push_back(std::move(item));
        }
        json result{{"experiment", value.experiment}, {"resolution", value.resolution}, {"frame", value.frame},
                    {"camera", value.camera ? cameraJson(*value.camera) : json(nullptr)}, {"passes", std::move(passes)},
                    {"textures", std::move(textures)}, {"buffers", std::move(buffers)}};
        if (value.scene)
            result["scene"] = sceneJson(*value.scene);
        result["project"] = value.project ? json{{"name", value.project->name}, {"root", value.project->root}} : json(nullptr);
        if (!value.errors.empty()) {
            auto& errors = result["shader_errors"] = json::array();
            for (const auto& error : value.errors)
                errors.push_back({{"file", error.file}, {"line", error.line}, {"message", error.message}});
        }
        return result;
    }
    json operator()(const SceneCommandResult& value) const {
        return {{"status", "ok"}, {"dirty", value.dirty}, {"undo_depth", value.undoDepth},
                {"redo_depth", value.redoDepth}, {"created", value.created}};
    }
    json operator()(const ParamsResult& value) const {
        return {{"applied", value.applied}, {"invalid", value.invalid}};
    }
    json operator()(const CameraState& value) const {
        return cameraJson(value);
    }
    json operator()(const CaptureResult& value) const {
        return {{"status", value.validationErrors.empty() ? "ok" : "error"}, {"frame", value.frame},
                {"out", value.out ? json(*value.out) : json(nullptr)}, {"gpu_ms", gpuJson(value.gpuMs)},
                {"validation_errors", value.validationErrors}};
    }
    json operator()(const TimingResult& value) const {
        return {{"last", gpuJson(value.gpu.last)}, {"avg_30", gpuJson(value.gpu.average)},
                {"samples", value.gpu.samples}, {"validation_errors", value.validationErrors}};
    }
};
}

ControlRequest decode(std::string_view name, const json& arguments) {
    if (!arguments.is_object())
        invalid("Tool arguments must be an object");
    if (name == "load_experiment") {
        keys(arguments, {"path"});
        return LoadExperiment{string(arguments, "path")};
    }
    if (name == "reload_experiment") {
        keys(arguments, {"reload_assets"});
        const auto assets = arguments.find("reload_assets");
        if (assets != arguments.end() && !assets->is_boolean())
            invalid("Expected a boolean for reload_assets");
        return ReloadExperiment{assets != arguments.end() && assets->get<bool>()};
    }
    if (name == "get_state") {
        keys(arguments, {"include_scene"});
        const auto scene = arguments.find("include_scene");
        if (scene != arguments.end() && !scene->is_boolean())
            invalid("Expected a boolean for include_scene");
        return GetState{scene != arguments.end() && scene->get<bool>()};
    }
    if (name == "scene_command")
        return decodeSceneCommand(arguments);
    if (name == "get_gpu_timings") {
        keys(arguments, {});
        return GetGpuTimings{};
    }
    if (name == "set_params") {
        keys(arguments, {"pass", "values"});
        SetParams result{string(arguments, "pass"), {}};
        const auto values = arguments.find("values");
        if (values == arguments.end() || !values->is_object())
            invalid("Expected an object for values");
        for (auto it = values->begin(); it != values->end(); ++it)
            result.values.emplace(it.key(), parameter(it.value()));
        return result;
    }
    if (name == "set_camera") {
        keys(arguments, {"pos", "target", "fov", "mode"});
        SetCamera result;
        if (arguments.contains("pos"))
            result.pos = coordinates(arguments["pos"], "pos");
        if (arguments.contains("target"))
            result.target = coordinates(arguments["target"], "target");
        if (arguments.contains("fov"))
            result.fov = scalar(arguments["fov"], "fov");
        if (arguments.contains("mode")) {
            result.mode = string(arguments, "mode");
            if (*result.mode != "orbit" && *result.mode != "free")
                invalid("Mode must be orbit or free");
        }
        return result;
    }
    if (name == "step_and_capture") {
        keys(arguments, {"frames", "out", "reset_sim"});
        StepAndCapture result;
        if (const auto frames = arguments.find("frames"); frames != arguments.end()) {
            if (!frames->is_number_integer() || *frames < 1 ||
                *frames > std::numeric_limits<std::uint32_t>::max())
                invalid("Expected a positive 32-bit integer for frames");
            result.frames = frames->get<std::uint32_t>();
        }
        if (arguments.contains("out"))
            result.out = string(arguments, "out");
        if (const auto reset = arguments.find("reset_sim"); reset != arguments.end()) {
            if (!reset->is_boolean())
                invalid("Expected a boolean for reset_sim");
            result.resetSim = reset->get<bool>();
        }
        return result;
    }
    invalid("Unknown tool");
}

json encode(const ControlReply& response) {
    const auto inner = std::visit(Encoded{}, response);
    const bool error = std::visit([](const auto& value) {
        using Type = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Type, ControlError>)
            return true;
        else if constexpr (std::is_same_v<Type, LoadResult>)
            return !value.ok;
        else if constexpr (std::is_same_v<Type, CaptureResult>)
            return !value.validationErrors.empty();
        else if constexpr (std::is_same_v<Type, ParamsResult>)
            return !value.invalid.empty();
        else
            return false;
    }, response);
    return {{"content", json::array({{{"type", "text"}, {"text", inner.dump(-1, ' ', false,
            json::error_handler_t::replace)}}})}, {"isError", error}};
}
}
