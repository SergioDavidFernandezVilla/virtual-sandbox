#include "control/McpReplies.hpp"
#include "control/McpScene.hpp"
#include <algorithm>
#include <cmath>

namespace vsb::mcp_wire {
using nlohmann::json;

std::string boundedUtf8(std::string_view text, std::size_t limit, bool& truncated) {
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i]);
        std::size_t count = first < 0x80 ? 1 : first >= 0xc2 && first <= 0xdf ? 2 :
            first >= 0xe0 && first <= 0xef ? 3 : first >= 0xf0 && first <= 0xf4 ? 4 : 0;
        bool valid = count && count <= text.size() - i;
        for (std::size_t j = 1; valid && j < count; ++j) {
            const auto byte = static_cast<unsigned char>(text[i + j]);
            valid = byte >= 0x80 && byte <= 0xbf && (j != 1 ||
                ((first != 0xe0 || byte >= 0xa0) && (first != 0xed || byte <= 0x9f) &&
                 (first != 0xf0 || byte >= 0x90) && (first != 0xf4 || byte <= 0x8f)));
        }
        const auto width = valid ? count : 3u;
        if (width > limit - result.size()) {
            truncated = true;
            break;
        }
        if (valid)
            result.append(text.substr(i, count));
        else
            result += "\xef\xbf\xbd";
        i += valid ? count : 1;
    }
    return result;
}

namespace {
std::string_view line(std::string_view text) { return text.substr(0, text.find_first_of("\r\n")); }

void shaderDiagnostics(json& result, const std::vector<ShaderError>& errors, bool fallback, bool verbose) {
    auto& values = result["shader_errors"] = json::array();
    bool truncated = false;
    const auto count = std::min<std::size_t>(errors.size(), verbose ? 32 : 8);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& error = errors[i];
        const auto text = verbose && !error.detail.empty() ? std::string_view(error.detail) : std::string_view(error.message);
        bool clipped = !verbose && (!error.detail.empty() || line(text).size() != text.size());
        auto file = boundedUtf8(error.file, verbose ? 4096 : 256, clipped);
        auto message = boundedUtf8(verbose ? text : line(text), verbose ? 4096 : 240, clipped);
        json entry{{"file", std::move(file)}, {"line", error.line}, {"message", std::move(message)},
                   {"fallback_active", fallback}};
        if (!error.code.empty()) entry["code"] = boundedUtf8(error.code, 96, clipped);
        if (!error.pass.empty()) entry["pass"] = boundedUtf8(error.pass, 96, clipped);
        if (clipped) entry["truncated"] = truncated = true;
        values.push_back(std::move(entry));
    }
    if (truncated || count != errors.size())
        result["shader_diagnostics"] = {{"truncated", true}, {"omitted", errors.size() - count}};
}

std::string_view validationCode(std::string_view value) {
    const auto start = value.find("VUID-");
    if (start == value.npos)
        return {};
    const auto text = value.substr(start);
    return text.substr(0, text.find_first_of(" \t\r\n]'"));
}

void validationDiagnostics(json& result, const std::vector<std::string>& errors,
                           const std::vector<ValidationDetail>& details, std::uint64_t total, bool verbose) {
    auto& values = result["validation_errors"] = json::array();
    const auto size = details.empty() ? errors.size() : details.size();
    const auto count = std::min<std::size_t>(size, verbose ? 32 : 8);
    if (!count)
        return;
    auto& structured = result["validation_diagnostics"];
    structured["entries"] = json::array();
    bool truncated = false;
    for (std::size_t i = 0; i < count; ++i) {
        const auto* detail = details.empty() ? nullptr : &details[i];
        auto message = std::string_view(detail ? detail->message : errors[i]);
        const auto code = detail && !detail->code.empty() ? std::string_view(detail->code) : validationCode(message);
        bool clipped = message.size() >= 4093 || (!verbose && line(message).size() != message.size());
        auto text = boundedUtf8(verbose ? message : line(message), verbose ? 4096 : 240, clipped);
        auto tag = boundedUtf8(code, 128, clipped);
        values.push_back(!verbose && !tag.empty() ? tag : text);
        json entry{{"code", tag.empty() ? json(nullptr) : json(std::move(tag))}, {"message", std::move(text)}};
        if (detail && !detail->pass.empty()) entry["pass"] = boundedUtf8(detail->pass, 96, clipped);
        entry["truncated"] = clipped;
        structured["entries"].push_back(std::move(entry));
        truncated |= clipped;
    }
    const auto omitted = std::max<std::uint64_t>(total, size) - count;
    structured["truncated"] = truncated || omitted != 0;
    structured["omitted"] = omitted;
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
    bool verbose;
    json operator()(const ControlError& value) const {
        bool truncated = false;
        json result{{"status", "error"}, {"message", boundedUtf8(value.message, verbose ? 4096 : 240, truncated)}};
        if (!value.code.empty()) result["code"] = value.code;
        if (!value.job.empty()) result["job_id"] = value.job;
        if (truncated) result["truncated"] = true;
        return result;
    }
    json operator()(const LoadResult& value) const {
        json result{{"status", value.ok ? "ok" : "error"}, {"experiment", value.experiment}, {"passes", value.passes}};
        shaderDiagnostics(result, value.errors, value.fallback, verbose);
        return result;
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
        if (!value.errors.empty())
            shaderDiagnostics(result, value.errors, value.fallback, verbose);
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
        json result{{"status", value.validationErrors.empty() ? "ok" : "error"}, {"frame", value.frame},
                {"out", value.out ? json(*value.out) : json(nullptr)}, {"gpu_ms", gpuJson(value.gpuMs)}};
        validationDiagnostics(result, value.validationErrors, value.validationDetails, value.validationCount, verbose);
        return result;
    }
    json operator()(const TimingResult& value) const {
        json result{{"last", gpuJson(value.gpu.last)}, {"avg_30", gpuJson(value.gpu.average)}, {"samples", value.gpu.samples}};
        validationDiagnostics(result, value.validationErrors, value.validationDetails, value.validationCount, verbose);
        return result;
    }
    json operator()(const JobInfo& value) const {
        constexpr std::array names{"queued", "running", "completed", "cancelled", "failed"};
        json result{{"job_id", value.id}, {"state", names[static_cast<unsigned>(value.state)]},
                    {"completed_frames", value.completed}, {"total_frames", value.total}};
        if (value.result) result["result"] = (*this)(*value.result);
        if (!value.error.empty()) {
            bool clipped = false;
            result["error"] = boundedUtf8(value.error, verbose ? 4096 : 240, clipped);
            if (clipped) result["truncated"] = true;
        }
        return result;
    }
    json operator()(const JsonResult& value) const { return *value.value; }
};
}

json encode(const ControlReply& response, bool verbose, Revisions* history, const GetState* selection) {
    auto inner = std::visit(Encoded{verbose}, response);
    if (const auto* state = std::get_if<SceneState>(&response); state && history && selection)
        inner = history->update(std::move(inner), *selection, state->generation);
    const bool error = inner.value("status", "") == "error" || std::visit([](const auto& value) {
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
