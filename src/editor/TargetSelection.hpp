#pragma once
#include "sandbox/RenderGraph.hpp"
namespace vsb {
struct TargetSelection {
    std::string name = "final";
    std::vector<std::string> choices;
    void refresh(const rg::Graph& graph);
};
}
