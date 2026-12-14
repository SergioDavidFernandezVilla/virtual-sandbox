#include "sandbox/RenderGraph.hpp"

namespace vsb::rg {
namespace {
constexpr unsigned writeMask = color_write | depth_write | storage_write | transfer_write;

Scope combine(Scope a, Scope b) {
    return {a.stages | b.stages, a.access | b.access};
}

struct Desired { Layout layout; Scope scope; };

Desired desired(Kind kind, const UseOf& use) {
    switch (use.use) {
    case Use::color_write:
        return {Layout::color, {color_output, color_write | ((use.load || use.blend) ? color_read : 0u)}};
    case Use::depth_load:
        return {Layout::depth_readonly, {early_depth | late_depth, depth_read}};
    case Use::depth_write:
        return {Layout::depth, {early_depth | late_depth, depth_read | depth_write}};
    case Use::sampled_read: return {Layout::sampled, {use.stages, sampled_read}};
    case Use::storage_read:
        return {kind == Kind::buffer ? Layout::undefined : Layout::general, {use.stages, storage_read}};
    case Use::storage_write:
        return {kind == Kind::buffer ? Layout::undefined : Layout::general, {use.stages, storage_write}};
    case Use::transfer_src:
        return {kind == Kind::buffer ? Layout::undefined : Layout::transfer_src,
                {use.stages ? use.stages : copy, transfer_read}};
    case Use::transfer_dst:
        return {kind == Kind::buffer ? Layout::undefined : Layout::transfer_dst,
                {use.stages ? use.stages : copy, transfer_write}};
    }
    throw std::logic_error("Unknown render graph use");
}
}

std::vector<Barrier> Planner::before(const Graph& graph, std::span<const UseOf> uses) {
    std::map<Physical, Desired> wanted;
    for (const auto& use : uses) {
        const auto& resource = graph.resources.at(use.resource);
        const Physical physical{use.resource, (resource.pingPong ? current[use.resource] : 0u) ^
                                             static_cast<unsigned>(use.alternate)};
        if (resource.lifetime == Lifetime::external && resource.kind == Kind::image)
            continue; // File textures enter after upload in sampled layout.
        const auto next = desired(resource.kind, use);
        const auto [it, inserted] = wanted.emplace(physical, next);
        if (!inserted) {
            if (it->second.layout != next.layout)
                throw Error("graph_incompatible_layout", {}, use.resource, "Conflicting layouts for '" + use.resource + "'");
            it->second.scope = combine(it->second.scope, next.scope);
        }
    }
    std::vector<Barrier> barriers;
    for (const auto& [physical, next] : wanted) {
        const auto kind = graph.resources.at(physical.resource).kind;
        auto& state = states[physical];
        const bool transition = state.layout != next.layout;
        const bool write = (next.scope.access & writeMask) != 0;
        const auto reads = next.scope.access & ~writeMask;
        bool visible = true;
        for (unsigned bit = 1; bit <= clear; bit <<= 1u)
            if ((next.scope.stages & bit) && (state.visible[bit] & reads) != reads)
                visible = false;
        Scope source;
        if (transition || write || !visible) {
            source = state.writer;
            source.stages |= state.layoutStages;
        }
        if (transition || write)
            source.stages |= state.readers.stages;
        if (transition || source.stages)
            barriers.push_back({physical.resource, physical.side, kind, state.layout, next.layout, source, next.scope});
        if (transition) {
            state.readers = {};
            state.visible.clear();
            state.layout = next.layout;
            state.layoutStages = next.scope.stages;
        }
        if (write) {
            state.writer = {next.scope.stages, next.scope.access & writeMask};
            state.readers = {};
            state.visible.clear();
        } else {
            state.readers = combine(state.readers, next.scope);
            for (unsigned bit = 1; bit <= clear; bit <<= 1u)
                if (next.scope.stages & bit)
                    state.visible[bit] |= reads;
        }
    }
    return barriers;
}

void Planner::finish(std::span<const UseOf> uses) {
    for (const auto& use : uses)
        if (use.alternate && use.use == Use::storage_write)
            current[use.resource] ^= 1u;
}

const char* name(Use use) {
    constexpr const char* names[]{"color_write", "depth_write", "sampled_read", "storage_read",
                                  "storage_write", "transfer_src", "transfer_dst", "depth_load"};
    return names[static_cast<unsigned>(use)];
}

const char* name(Layout layout) {
    constexpr const char* names[]{"undefined", "general", "color_attachment", "depth_attachment",
                                  "shader_read_only", "transfer_src", "transfer_dst", "depth_read_only"};
    return names[static_cast<unsigned>(layout)];
}
}
