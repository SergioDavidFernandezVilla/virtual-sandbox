#include "sandbox/RenderGraph.hpp"
#include <algorithm>
#include <set>

namespace vsb::rg {
namespace {
bool writes(Use use) {
    return use == Use::color_write || use == Use::depth_write || use == Use::storage_write ||
           use == Use::transfer_dst;
}

bool valid(const Resource& resource, const UseOf& use) {
    if (use.alternate && (!resource.pingPong || use.use != Use::storage_write))
        return false;
    if (resource.lifetime == Lifetime::external && writes(use.use))
        return false;
    switch (use.use) {
    case Use::color_write:
    case Use::sampled_read: return resource.kind != Kind::buffer;
    case Use::depth_load:
    case Use::depth_write: return resource.kind == Kind::depth;
    default: return resource.kind != Kind::depth;
    }
}
}

void Graph::compile() {
    order.clear();
    std::map<std::string, std::size_t> ids;
    std::vector<std::set<std::size_t>> edges(passes.size());
    std::vector<std::size_t> incoming(passes.size());
    const auto link = [&](std::size_t from, std::size_t to) {
        if (edges[from].insert(to).second)
            ++incoming[to];
    };
    for (std::size_t i = 0; i < passes.size(); ++i)
        if (!ids.emplace(passes[i].name, i).second)
            throw Error("graph_duplicate_pass", passes[i].name, {}, "Duplicate graph pass");

    struct Accesses { std::vector<std::size_t> writers, readers; };
    std::map<std::string, Accesses> accesses;
    for (std::size_t i = 0; i < passes.size(); ++i) {
        const auto& pass = passes[i];
        for (const auto& dependency : pass.after) {
            const auto found = ids.find(dependency);
            if (found == ids.end())
                throw Error("graph_unknown_pass", pass.name, {}, "Unknown dependency '" + dependency + "'");
            link(found->second, i);
        }
        for (const auto& use : pass.uses) {
            const auto found = resources.find(use.resource);
            if (found == resources.end())
                throw Error("graph_unknown_resource", pass.name, use.resource, "Unknown resource '" + use.resource + "'");
            if (!valid(found->second, use))
                throw Error("graph_invalid_access", pass.name, use.resource, "Invalid use of '" + use.resource + "'");
            auto& access = accesses[use.resource];
            if (writes(use.use) && (access.writers.empty() || access.writers.back() != i))
                access.writers.push_back(i);
            if (!writes(use.use) || use.load)
                access.readers.push_back(i);
        }
    }
    for (auto& [resource, access] : accesses) {
        for (std::size_t i = 1; i < access.writers.size(); ++i)
            link(access.writers[i - 1], access.writers[i]);
        for (const auto reader : access.readers) {
            const auto writer = std::ranges::lower_bound(access.writers, reader);
            const auto next = std::ranges::upper_bound(access.writers, reader);
            if (writer != access.writers.begin()) {
                link(*std::prev(writer), reader);
            } else if (!resources.at(resource).initialized) {
                if (next == access.writers.end() || (writer != access.writers.end() && *writer == reader))
                    throw Error("graph_missing_writer", passes[reader].name, resource,
                                "No initial contents or writer for '" + resource + "'");
                if (std::next(next) != access.writers.end())
                    throw Error("graph_ambiguous_writer", passes[reader].name, resource,
                                "Multiple later writers for '" + resource + "'");
                link(*next, reader);
                continue;
            }
            if (writer != access.writers.end() && *writer != reader)
                link(reader, *writer);
        }
    }

    std::set<std::size_t> ready;
    for (std::size_t i = 0; i < incoming.size(); ++i)
        if (!incoming[i])
            ready.insert(i);
    while (!ready.empty()) {
        const auto pass = *ready.begin();
        ready.erase(ready.begin());
        order.push_back(pass);
        for (const auto next : edges[pass])
            if (!--incoming[next])
                ready.insert(next);
    }
    if (order.size() != passes.size()) {
        // Every node left in Kahn's residual graph has a predecessor there.
        std::vector<std::size_t> predecessor(passes.size());
        for (std::size_t i = 0; i < passes.size(); ++i)
            if (incoming[i])
                for (const auto next : edges[i])
                    if (incoming[next])
                        predecessor[next] = i;
        auto node = static_cast<std::size_t>(std::ranges::find_if(incoming, [](auto n) { return n != 0; }) - incoming.begin());
        std::set<std::size_t> seen;
        while (seen.insert(node).second)
            node = predecessor[node];
        throw Error("graph_cycle", passes[node].name, {},
                    "Dependency cycle at '" + passes[node].name + "' after '" + passes[predecessor[node]].name + "'");
    }
    Planner planner;
    for (const auto index : order) {
        const auto& pass = passes[index];
        try {
            planner.before(*this, pass.uses);
            planner.finish(pass.uses);
        } catch (Error& error) {
            error.pass = pass.name;
            throw;
        }
    }
}
}
