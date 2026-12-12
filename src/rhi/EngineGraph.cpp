#include "rhi/EngineControl.hpp"
#include "control/McpReplies.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <algorithm>

namespace vsb {
namespace {
using nlohmann::json;

const char* name(rg::Kind kind) {
    switch (kind) {
    case rg::Kind::image: return "image";
    case rg::Kind::buffer: return "buffer";
    case rg::Kind::depth: return "depth";
    }
    return "";
}

const char* name(rg::Lifetime lifetime) {
    switch (lifetime) {
    case rg::Lifetime::transient: return "transient";
    case rg::Lifetime::persistent: return "persistent";
    case rg::Lifetime::external: return "external";
    }
    return "";
}

json scope(rg::Scope value) {
    constexpr const char* stages[]{"compute", "vertex", "fragment", "color_output",
                                    "early_depth", "late_depth", "copy", "clear"};
    constexpr const char* accesses[]{"color_read", "color_write", "depth_read", "depth_write",
                                    "sampled_read", "storage_read", "storage_write", "transfer_read", "transfer_write"};
    const auto flags = [](unsigned mask, const auto& names) {
        auto result = json::array();
        for (unsigned i = 0; i < std::size(names); ++i)
            if (mask & (1u << i))
                result.push_back(names[i]);
        return result;
    };
    return {{"stages", flags(value.stages, stages)}, {"access", flags(value.access, accesses)}};
}

struct Page {
    json items = json::array();
    std::size_t used = 0, limit, budget;

    bool add(json item) {
        const auto bytes = item.dump().size() + 1;
        if (items.size() == limit || used + bytes > budget)
            return false;
        used += bytes;
        items.push_back(std::move(item));
        return true;
    }
};

void finish(json& result, const char* key, Page page, std::size_t offset, std::size_t total) {
    const auto next = offset + page.items.size();
    if (next < total)
        result[std::string("next_") + key] = next;
    result[key] = std::move(page.items);
}
}

ControlReply EngineControl::perform(const GetRenderGraph& request) {
    if (!runtime_.active())
        return ControlError{"No active experiment", "no_experiment"};
    const auto& experiment = runtime_.experiment();
    const auto& graph = experiment.graph();
    const auto barriers = experiment.referenceBarriers();
    auto result = std::make_shared<json>(json{{"plan", "initial_frame"}, {"generation", runtime_.generation()},
        {"pass_count", graph.order.size()}, {"resource_count", graph.resources.size()}});
    bool clipped = false;
    const auto label = [&](std::string_view value) { return mcp_wire::boundedUtf8(value, 96, clipped); };

    Page passes{json::array(), 0, request.limit, 4000};
    for (std::size_t i = request.offset; i < graph.order.size(); ++i) {
        const auto& pass = graph.passes[graph.order[i]];
        auto item = json{{"name", label(pass.name)}, {"type", pass.type}, {"uses", json::array()}};
        for (const auto& use : pass.uses) {
            auto entry = json::array({label(use.resource), rg::name(use.use)});
            if (item["uses"].size() >= 8 || item.dump().size() + entry.dump().size() > 2400) {
                item["use_count"] = pass.uses.size();
                clipped = true;
                break;
            }
            item["uses"].push_back(std::move(entry));
        }
        if (!passes.add(std::move(item)))
            break;
    }
    finish(*result, "passes", std::move(passes), request.offset, graph.order.size());

    Page resources{json::array(), 0, request.limit, 3500};
    auto resource = graph.resources.begin();
    std::advance(resource, static_cast<std::ptrdiff_t>(std::min<std::size_t>(request.offset, graph.resources.size())));
    for (; resource != graph.resources.end(); ++resource) {
        const auto& [key, value] = *resource;
        auto item = json::array({label(key), name(value.kind), name(value.lifetime)});
        if (value.pingPong)
            item.push_back("ping_pong");
        if (!resources.add(std::move(item)))
            break;
    }
    finish(*result, "resources", std::move(resources), request.offset, graph.resources.size());

    std::size_t imageCount = 0, bufferCount = 0, transitions = 0, barrierIndex = 0;
    Page details{json::array(), 0, request.limit, 7500};
    bool detailsFull = false;
    for (std::size_t i = 0; i < barriers.size(); ++i) {
        for (const auto& barrier : barriers[i]) {
            imageCount += barrier.kind != rg::Kind::buffer;
            bufferCount += barrier.kind == rg::Kind::buffer;
            transitions += barrier.oldLayout != barrier.newLayout;
            if (barrierIndex++ < request.barrierOffset || !request.verbose || detailsFull)
                continue;
            auto detail = json{{"before", i > graph.order.size() ? json("@summary_copy") :
                i ? json(label(graph.passes[graph.order[i - 1]].name)) : json("@reset")},
                {"resource", label(barrier.resource)}, {"side", barrier.side},
                {"src", scope(barrier.source)}, {"dst", scope(barrier.destination)}};
            if (barrier.kind != rg::Kind::buffer)
                detail["layout"] = {rg::name(barrier.oldLayout), rg::name(barrier.newLayout)};
            detailsFull = !details.add(std::move(detail));
        }
    }
    (*result)["barriers"] = {{"image", imageCount}, {"buffer", bufferCount}, {"transitions", transitions}};
    if (request.verbose)
        finish(*result, "barrier_details", std::move(details), request.barrierOffset, barrierIndex);
    if (clipped)
        (*result)["truncated"] = true;
    return JsonResult{std::move(result)};
}
}
