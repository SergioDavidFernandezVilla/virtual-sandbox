#include "control/McpHandler.hpp"
#include "control/ControlQueue.hpp"
#include <nlohmann/json.hpp>

namespace vsb {
namespace mcp_wire {
nlohmann::json tools();
ControlRequest decode(std::string_view name, const nlohmann::json& arguments);
nlohmann::json encode(const ControlReply& response);
}

namespace {
using nlohmann::json;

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

McpReply dispatch(const json& request, ControlQueue& queue) {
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

    try {
        const auto tool = (*params)["name"].get<std::string_view>();
        const auto arguments = params->value("arguments", json::object());
        auto response = queue.submit(mcp_wire::decode(tool, arguments));
        return {"", id->dump(), std::string(tool), std::move(response)};
    } catch (const std::invalid_argument& error) {
        return immediate(failure(*id, -32602, error.what()));
    } catch (const std::exception&) {
        return immediate(failure(*id, -32603, "Internal error"));
    }
}
}


bool McpReply::ready() const {
    return !response.valid() || response.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
}

std::string McpReply::finish() {
    if (!response.valid())
        return std::move(line);
    const auto requestId = json::parse(id);
    try {
        return wire(success(requestId, mcp_wire::encode(response.get())));
    } catch (const std::exception&) {
        return wire(failure(requestId, -32603, "Internal error"));
    }
}

McpReply McpHandler::handle_line(std::string_view line) {
    return dispatch(json::parse(line, nullptr, false), queue_);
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
