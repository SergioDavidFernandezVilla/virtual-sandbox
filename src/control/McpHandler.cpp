#include "control/McpHandler.hpp"
#include "control/ControlQueue.hpp"
#include "control/LocalSocket.hpp"
#include "control/McpReplies.hpp"
#include "core/Telemetry.hpp"
#include <nlohmann/json.hpp>

namespace vsb {
namespace {
using nlohmann::json;
std::atomic_uint64_t nextClient{0}, nextRequest{0};

json failure(const json& id, int code, std::string_view message) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}

json success(const json& id, json result) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"result", std::move(result)}};
}

std::string wire(const json& reply) {
    return reply.dump(-1, ' ', false, json::error_handler_t::replace);
}

McpReply immediate(const json& reply) {
    McpReply result;
    result.line = wire(reply);
    return result;
}

McpReply dispatch(const json& request, ControlQueue& queue, RequestContext& context, SessionContext& model) {
    if (request.is_discarded())
        return immediate(failure(nullptr, -32700, "Parse error"));
    if (!request.is_object() || !request.contains("jsonrpc") || request["jsonrpc"] != "2.0" ||
        !request.contains("method") || !request["method"].is_string())
        return immediate(failure(nullptr, -32600, "Invalid request"));

    const auto id = request.find("id");
    if (id == request.end())
        return {}; // Notifications, including notifications/initialized, have no reply.
    if (!id->is_number() && !id->is_string() && !id->is_null())
        return immediate(failure(nullptr, -32600, "Invalid request id"));

    const auto method = request["method"].get<std::string_view>();
    const auto params = request.find("params");
    if (params != request.end() && !params->is_object())
        return immediate(failure(*id, -32602, "Expected an object for params"));
    if (method == "initialize")
        return immediate(success(*id, {{"protocolVersion", "2024-11-05"}, {"capabilities", {{"tools", json::object()}}},
                             {"serverInfo", {{"name", "virtualSandbox"}, {"version", "0.4.0"}}}}));
    if (method == "ping")
        return immediate(success(*id, json::object()));
    if (method == "tools/list")
        return immediate(success(*id, {{"tools", mcp_wire::tools()}}));
    if (method != "tools/call")
        return immediate(failure(*id, -32601, "Method not found"));
    if (params == request.end() || !params->contains("name") || !(*params)["name"].is_string())
        return immediate(failure(*id, -32602, "Expected a tool name"));

    McpReply reply;
    reply.tool = (*params)["name"].get<std::string>();
    try {
        auto arguments = params->value("arguments", json::object());
        if (arguments.is_object() && arguments.contains("verbose")) {
            if (!arguments["verbose"].is_boolean())
                throw std::invalid_argument("Expected a boolean for verbose");
            reply.verbose = arguments["verbose"].get<bool>();
            if (reply.tool != "get_render_graph")
                arguments.erase("verbose");
        }
        auto decoded = mcp_wire::decode(reply.tool, arguments);
        if (const auto* selection = std::get_if<GetState>(&decoded)) reply.selection = *selection;
        if (const auto* updated = std::get_if<SessionContext>(&decoded)) {
            model = *updated;
            context.model = model;
        }
        reply.id = id->dump();
        reply.response = queue.submit(std::move(decoded), context);
    } catch (const std::invalid_argument& error) {
        bool clipped = false;
        reply.line = wire(failure(*id, -32602, mcp_wire::boundedUtf8(error.what(), 240, clipped)));
    } catch (const std::exception&) {
        reply.line = wire(failure(*id, -32603, "Internal error"));
    }
    return reply;
}
}


bool McpReply::ready() const {
    return !response.valid() || response.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

std::string McpReply::finish() {
    bool ok = false;
    std::string job;
    if (response.valid()) {
        const auto requestId = json::parse(id);
        try {
            const auto value = response.get();
            if (const auto* info = std::get_if<JobInfo>(&value)) job = info->id;
            if (const auto* capture = std::get_if<CaptureResult>(&value)) job = capture->job;
            if (const auto* error = std::get_if<ControlError>(&value)) job = error->job;
            auto encoded = mcp_wire::encode(value, verbose, revisions.get(), selection ? &*selection : nullptr);
            ok = !encoded.at("isError").get<bool>();
            line = wire(success(requestId, std::move(encoded)));
            if (line.size() > maxMcpLine) {
                ok = false;
                line = wire(failure(requestId, -32001, "Response exceeds 1 MiB; request fewer sections or entities"));
            }
        } catch (const std::exception&) {
            ok = false;
            line = wire(failure(requestId, -32603, "Internal error"));
        }
    }
    if (line.size() > maxMcpLine)
        line = wire(failure(nullptr, -32001, "Response exceeds 1 MiB"));
    if (telemetry && !tool.empty()) {
        const auto duration = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        bool clipped = false;
        telemetry->mcpCall(context, mcp_wire::boundedUtf8(tool, 128, clipped), inputBytes, line.size(), duration, ok, job);
    }
    return std::move(line);
}

McpHandler::McpHandler(ControlQueue& queue) : queue_(queue), client_(++nextClient),
    revisions_(std::make_shared<mcp_wire::Revisions>()) {}

McpReply McpHandler::handle_line(std::string_view line) {
    const auto start = std::chrono::steady_clock::now();
    RequestContext context{client_, ++nextRequest, model_};
    auto reply = dispatch(json::parse(line, nullptr, false), queue_, context, model_);
    reply.context = std::move(context);
    reply.start = start;
    reply.inputBytes = line.size();
    reply.telemetry = queue_.telemetry();
    reply.revisions = revisions_;
    return reply;
}

bool isMcpResponse(std::string_view line) {
    const auto reply = json::parse(line, nullptr, false);
    if (!reply.is_object() || !reply.contains("jsonrpc") || reply["jsonrpc"] != "2.0" ||
        !reply.contains("id") || reply.contains("result") == reply.contains("error"))
        return false;
    const auto& id = reply["id"];
    if (!id.is_number() && !id.is_string() && !id.is_null())
        return false;
    if (!reply.contains("error"))
        return true;
    const auto& error = reply["error"];
    return error.is_object() && error.contains("code") && error["code"].is_number_integer() &&
           error.contains("message") && error["message"].is_string();
}
}
