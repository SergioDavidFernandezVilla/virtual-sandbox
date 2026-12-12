#include "control/McpReplies.hpp"
#include <algorithm>

namespace vsb::mcp_wire {
using nlohmann::json;

json Revisions::update(json result, const GetState& request, std::uint64_t generation) {
    if (!request.sections.empty()) {
        for (const auto& [section, key] : {std::pair{"params", "passes"}, {"scene", "scene"}, {"camera", "camera"},
                                            {"assets", "textures"}, {"assets", "buffers"}, {"project", "project"}})
            if (std::ranges::find(request.sections, section) == request.sections.end())
                result.erase(key);
    }
    if (!request.revision && !request.since)
        return result;

    const json filters = {request.includeScene, request.sections, request.passes, request.entities};
    json values{{"params", json::object()}, {"scene", json::object()}};
    if (result.contains("passes"))
        for (const auto& pass : result["passes"])
            for (const auto& param : pass["params"])
                values["params"][pass["name"].get<std::string>()][param["name"].get<std::string>()] = param["value"];
    if (result.contains("scene"))
        for (const auto& entity : result["scene"]["entities"])
            values["scene"][entity["id"].get<std::string>()] = entity;
    const auto resync = [&] {
        return json{{"status", "error"}, {"code", "resync_required"},
                    {"message", "Request a new revision with the same filters or narrower sections"}};
    };
    if (values.dump(-1, ' ', false, json::error_handler_t::replace).size() > 512 * 1024)
        return resync();
    if (request.since) {
        const auto base = std::ranges::find(history_, *request.since, &Snapshot::id);
        if (base == history_.end() || base->generation != generation || base->filters != filters)
            return resync();
        json diff{{"params", json::object()}, {"scene", {{"upsert", json::array()}, {"removed", json::array()}}}};
        for (const auto& [pass, params] : values["params"].items())
            for (const auto& [name, value] : params.items())
                if (!base->values["params"].contains(pass) || !base->values["params"][pass].contains(name) ||
                    base->values["params"][pass][name] != value)
                    diff["params"][pass][name] = value;
        for (const auto& [id, entity] : values["scene"].items())
            if (!base->values["scene"].contains(id) || base->values["scene"][id] != entity)
                diff["scene"]["upsert"].push_back(entity);
        for (const auto& [id, entity] : base->values["scene"].items())
            if (!values["scene"].contains(id))
                diff["scene"]["removed"].push_back(id);
        result.erase("passes");
        if (result.contains("scene"))
            result["scene"].erase("entities");
        result["diff"] = std::move(diff);
    }
    result["revision"] = std::to_string(++next_);
    history_.push_back({result["revision"].get<std::string>(), generation, filters, std::move(values)});
    if (history_.size() > 8)
        history_.pop_front();
    return result;
}
}
