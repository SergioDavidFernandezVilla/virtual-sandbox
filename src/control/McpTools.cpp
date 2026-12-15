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
{"name":"get_neural_metrics","description":"Read the visible neural SDF step, total/data/Eikonal losses, spatial norm and error, parameter gradient norm, range and nonfinite counts.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}},
{"name":"get_gpu_timings","description":"Read the latest GPU frame and 30-frame averages.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}},
{"name":"get_render_graph","description":"Read the compiled initial-frame pass order, resources and barrier counts. Request verbose for barrier details.","inputSchema":{"type":"object","properties":{"offset":{"type":"integer","minimum":0},"limit":{"type":"integer","minimum":1,"maximum":32,"default":8},"barrier_offset":{"type":"integer","minimum":0}},"additionalProperties":false}},
{"name":"start_render_job","description":"Queue a nonblocking render or parameter sweep.","inputSchema":{"type":"object","properties":{"frames":{"type":"integer","minimum":1,"maximum":4294967295},"out":{"type":"string"},"reset_sim":{"type":"boolean"},"sweep":{"type":"array","minItems":1,"maxItems":128,"items":{"type":"object","properties":{"pass":{"type":"string"},"values":{"type":"object"},"frames":{"type":"integer","minimum":1}},"required":["pass","values","frames"],"additionalProperties":false}}},"additionalProperties":false}},
{"name":"get_job","description":"Read render job progress or its final result.","inputSchema":{"type":"object","properties":{"job_id":{"type":"string"}},"required":["job_id"],"additionalProperties":false}},
{"name":"cancel_job","description":"Cancel a render job at a frame boundary.","inputSchema":{"type":"object","properties":{"job_id":{"type":"string"}},"required":["job_id"],"additionalProperties":false}},
{"name":"get_session_metrics","description":"Read session telemetry aggregates and the JSONL path.","inputSchema":{"type":"object","properties":{},"additionalProperties":false}},
{"name":"set_session_context","description":"Set or clear optional model identifiers on this connection.","inputSchema":{"type":"object","properties":{"session_id":{"type":"string"},"model_id":{"type":"string"},"task_id":{"type":"string"}},"additionalProperties":false}}
])");
        list.push_back(sceneTool());
        for (auto& tool : list) {
            auto& properties = tool["inputSchema"]["properties"];
            properties["verbose"] = {{"type", "boolean"}, {"default", false}};
            if (tool["name"] == "get_state")
                properties.update(json::parse(R"({"revision":{"type":"boolean"},"since_revision":{"type":"string"},"sections":{"type":"array","items":{"enum":["params","scene","camera","assets","project"]}},"passes":{"type":"array","items":{"type":"string"}},"entities":{"type":"array","items":{"type":"string"}}})"));
        }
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

bool flag(const json& arguments, const char* name) {
    const auto field = arguments.find(name);
    if (field == arguments.end()) return false;
    if (!field->is_boolean()) invalid(std::string("Expected a boolean for ") + name);
    return field->get<bool>();
}

std::uint32_t frameCount(const json& field) {
    if (!field.is_number_integer() || field < 1 || field > std::numeric_limits<std::uint32_t>::max())
        invalid("Expected a positive 32-bit integer for frames");
    return field.get<std::uint32_t>();
}

std::uint32_t boundedInteger(const json& arguments, const char* name, std::uint32_t fallback,
                             std::uint32_t minimum, std::uint32_t maximum) {
    const auto field = arguments.find(name);
    if (field == arguments.end())
        return fallback;
    if (!field->is_number_integer() || *field < minimum || *field > maximum)
        invalid(std::string("Integer out of range for ") + name);
    return field->get<std::uint32_t>();
}

SetParams params(const json& arguments) {
    SetParams result{string(arguments, "pass"), {}};
    const auto values = arguments.find("values");
    if (values == arguments.end() || !values->is_object()) invalid("Expected an object for values");
    for (auto it = values->begin(); it != values->end(); ++it)
        result.values.emplace(it.key(), parameter(it.value()));
    return result;
}

std::vector<std::string> list(const json& arguments, const char* field) {
    if (!arguments.contains(field)) return {};
    const auto& values = arguments[field];
    if (!values.is_array() || values.size() > 128) invalid(std::string("Invalid list for ") + field);
    std::vector<std::string> output;
    for (const auto& value : values) {
        if (!value.is_string() || value.get_ref<const std::string&>().empty() ||
            value.get_ref<const std::string&>().size() > 128)
            invalid(std::string("Expected string entries for ") + field);
        output.push_back(value.get<std::string>());
    }
    std::ranges::sort(output);
    output.erase(std::unique(output.begin(), output.end()), output.end());
    return output;
}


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
        keys(arguments, {"include_scene", "revision", "since_revision", "sections", "passes", "entities"});
        GetState result;
        result.includeScene = flag(arguments, "include_scene");
        result.revision = flag(arguments, "revision");
        if (arguments.contains("since_revision")) result.since = string(arguments, "since_revision");
        result.sections = list(arguments, "sections");
        result.passes = list(arguments, "passes");
        result.entities = list(arguments, "entities");
        for (const auto& section : result.sections)
            if (section != "params" && section != "scene" && section != "camera" && section != "assets" && section != "project")
                invalid("Unknown state section");
        result.includeScene |= !result.entities.empty() || std::ranges::find(result.sections, "scene") != result.sections.end();
        return result;
    }
    if (name == "scene_command")
        return decodeSceneCommand(arguments);
    if (name == "get_neural_metrics") {
        keys(arguments, {});
        return GetNeuralMetrics{};
    }
    if (name == "get_gpu_timings") {
        keys(arguments, {});
        return GetGpuTimings{};
    }
    if (name == "get_render_graph") {
        keys(arguments, {"offset", "limit", "barrier_offset", "verbose"});
        constexpr auto max = std::numeric_limits<std::uint32_t>::max();
        return GetRenderGraph{boundedInteger(arguments, "offset", 0, 0, max),
            boundedInteger(arguments, "limit", 8, 1, 32),
            boundedInteger(arguments, "barrier_offset", 0, 0, max), flag(arguments, "verbose")};
    }
    if (name == "set_params") {
        keys(arguments, {"pass", "values"});
        return params(arguments);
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
    if (name == "step_and_capture" || name == "start_render_job") {
        if (name == "step_and_capture") keys(arguments, {"frames", "out", "reset_sim"});
        else keys(arguments, {"frames", "out", "reset_sim", "sweep"});
        StepAndCapture result;
        if (arguments.contains("frames")) result.frames = frameCount(arguments["frames"]);
        if (arguments.contains("out"))
            result.out = string(arguments, "out");
        result.resetSim = flag(arguments, "reset_sim");
        if (name == "step_and_capture") return result;
        StartRenderJob job{std::move(result), {}};
        if (const auto sweep = arguments.find("sweep"); sweep != arguments.end()) {
            if (arguments.contains("frames") || !sweep->is_array() || sweep->empty() || sweep->size() > 128)
                invalid("Expected 1–128 sweep steps in place of frames");
            std::uint64_t total = 0;
            for (const auto& step : *sweep) {
                if (!step.is_object() || !step.contains("frames")) invalid("Sweep steps require frames");
                keys(step, {"pass", "values", "frames"});
                const auto frames = frameCount(step["frames"]);
                total += frames;
                if (total > std::numeric_limits<std::uint32_t>::max()) invalid("Sweep frame count is too large");
                job.sweep.push_back({params(step), frames});
            }
            job.capture.frames = static_cast<std::uint32_t>(total);
        }
        return job;
    }
    if (name == "get_job" || name == "cancel_job") {
        keys(arguments, {"job_id"});
        const auto id = string(arguments, "job_id");
        if (name == "get_job") return GetJob{id};
        return CancelJob{id};
    }
    if (name == "get_session_metrics") {
        keys(arguments, {});
        return GetSessionMetrics{};
    }
    if (name == "set_session_context") {
        keys(arguments, {"session_id", "model_id", "task_id"});
        const auto id = [&](const char* key) {
            if (!arguments.contains(key)) return std::string{};
            auto value = string(arguments, key);
            if (value.size() > 128) invalid("Context IDs must fit within 128 UTF-8 bytes");
            return value;
        };
        return SessionContext{id("session_id"), id("model_id"), id("task_id")};
    }
    invalid("Unknown tool");
}

}
