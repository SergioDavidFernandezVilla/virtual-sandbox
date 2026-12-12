#include "editor/TargetSelection.hpp"
#include <algorithm>

namespace vsb {
void TargetSelection::refresh(const rg::Graph& graph) {
    choices = {"final"};
    for (auto index : graph.order) {
        for (const auto& use : graph.passes.at(index).uses) {
            const auto& resource = graph.resources.at(use.resource);
            if (resource.kind == rg::Kind::buffer || resource.lifetime == rg::Lifetime::external)
                continue;
            if (use.use != rg::Use::storage_write && use.use != rg::Use::color_write &&
                use.use != rg::Use::depth_write && use.use != rg::Use::transfer_dst)
                continue;
            if (std::ranges::find(choices, use.resource) == choices.end())
                choices.push_back(use.resource);
        }
    }
    if (std::ranges::find(choices, name) == choices.end())
        name = "final";
}
}
