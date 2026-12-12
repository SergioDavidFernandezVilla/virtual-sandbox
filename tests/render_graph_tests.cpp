#include "sandbox/RenderGraph.hpp"
#include <iostream>

using namespace vsb::rg;
namespace {
void check(bool condition, const char* message) {
    if (!condition)
        throw std::runtime_error(message);
}

void reject(Graph graph, const char* code) {
    try {
        graph.compile();
    } catch (const Error& error) {
        check(error.code == code && !error.pass.empty(), "Unexpected graph diagnostic");
        return;
    }
    throw std::runtime_error("Invalid graph accepted");
}

void orderAndValidation() {
    Graph graph;
    graph.resources = {{"image", {Kind::image}}, {"import", {Kind::image, Lifetime::external, true}},
        {"buffer", {Kind::buffer, Lifetime::persistent, true}}};
    graph.passes = {
        {"read", "graphics", {{"image", Use::sampled_read, fragment}}, {}},
        {"imported", "graphics", {{"import", Use::sampled_read, vertex}, {"buffer", Use::storage_read, vertex}}, {}},
        {"write", "compute", {{"image", Use::storage_write, compute}}, {}},
        {"unrelated", "compute", {}, {}}
    };
    graph.compile();
    check(graph.order == std::vector<std::size_t>{1, 2, 0, 3}, "Unstable topological order");
    auto invalid = graph;
    invalid.passes[0].uses[0].resource = "missing";
    reject(invalid, "graph_unknown_resource");
    invalid = graph;
    invalid.passes[2].after = {"read"};
    reject(invalid, "graph_cycle");
    invalid = graph;
    invalid.passes[3].uses = {{"image", Use::storage_write, compute}};
    reject(invalid, "graph_ambiguous_writer");
    invalid.passes[2].uses.clear();
    invalid.passes[3].uses.clear();
    reject(invalid, "graph_missing_writer");
    invalid.passes = {{"load", "render_2d", {{"image", Use::color_write, 0, true}}, {}}};
    reject(invalid, "graph_missing_writer");
    invalid.passes = {
        {"a", "compute", {{"image", Use::storage_write, compute}, {"other", Use::storage_read, compute}}, {}},
        {"b", "compute", {{"other", Use::storage_write, compute}, {"image", Use::storage_read, compute}}, {}}
    };
    invalid.resources.emplace("other", Resource{Kind::image});
    reject(invalid, "graph_cycle");
}

void transitions() {
    Graph graph;
    graph.resources = {{"field", {Kind::image}}, {"a", {Kind::image}}, {"b", {Kind::image}},
                       {"instances", {Kind::buffer, Lifetime::persistent}}};
    Planner planner;
    const UseOf produce[]{{"field", Use::storage_write, compute}, {"instances", Use::storage_write, compute}};
    check(planner.before(graph, produce) == std::vector<Barrier>{
        {"field", 0, Kind::image, Layout::undefined, Layout::general, {}, {compute, storage_write}}},
        "First compute barriers");
    const UseOf draw[]{{"instances", Use::storage_read, vertex}, {"field", Use::sampled_read, fragment},
                       {"a", Use::color_write}, {"b", Use::color_write}};
    check(planner.before(graph, draw) == std::vector<Barrier>{
        {"a", 0, Kind::image, Layout::undefined, Layout::color, {}, {color_output, color_write}},
        {"b", 0, Kind::image, Layout::undefined, Layout::color, {}, {color_output, color_write}},
        {"field", 0, Kind::image, Layout::general, Layout::sampled, {compute, storage_write}, {fragment, sampled_read}},
        {"instances", 0, Kind::buffer, Layout::undefined, Layout::undefined, {compute, storage_write}, {vertex, storage_read}}},
        "Compute to graphics barriers");
    const UseOf combine[]{{"a", Use::storage_read, compute}, {"b", Use::storage_read, compute}};
    check(planner.before(graph, combine) == std::vector<Barrier>{
        {"a", 0, Kind::image, Layout::color, Layout::general, {color_output, color_write}, {compute, storage_read}},
        {"b", 0, Kind::image, Layout::color, Layout::general, {color_output, color_write}, {compute, storage_read}}},
        "MRT color to compute barriers");
    check(planner.before(graph, combine).empty(), "Redundant read after read barrier");
    const UseOf vertexRead[]{{"b", Use::storage_read, vertex}};
    check(planner.before(graph, vertexRead) == std::vector<Barrier>{
        {"b", 0, Kind::image, Layout::general, Layout::general, {color_output | compute, color_write},
         {vertex, storage_read}}}, "Fan-out orders the previous layout transition at the new stage");
    const UseOf nextLayer[]{{"a", Use::color_write, 0, true, false, true}};
    check(planner.before(graph, nextLayer) == std::vector<Barrier>{
        {"a", 0, Kind::image, Layout::general, Layout::color, {color_output | compute, color_write},
         {color_output, color_read | color_write}}}, "LOAD blend hazards");
    const UseOf output[]{{"a", Use::transfer_src}};
    check(planner.before(graph, output) == std::vector<Barrier>{
        {"a", 0, Kind::image, Layout::color, Layout::transfer_src, {color_output, color_write},
         {copy, transfer_read}}}, "Readback transition");
}

void persistentFrames() {
    Graph graph;
    graph.resources = {{"ssbo", {Kind::buffer, Lifetime::persistent, true}},
                       {"ping", {Kind::image, Lifetime::persistent, true, true}}};
    const UseOf reset[]{{"ping", Use::transfer_dst, clear}, {"ping", Use::transfer_dst, clear, false, true},
                        {"ssbo", Use::transfer_dst, copy}};
    const UseOf step[]{{"ping", Use::storage_read, compute}, {"ping", Use::storage_write, compute, false, true},
                       {"ssbo", Use::storage_read, compute}, {"ssbo", Use::storage_write, compute}};
    const UseOf sample[]{{"ping", Use::sampled_read, fragment}};
    Planner planner;
    check(planner.before(graph, reset).size() == 2 &&
          planner.states.at({"ssbo", 0}).writer == Scope{copy, transfer_write},
          "Reset did not initialize both sides and buffer");
    for (unsigned frame = 0; frame < 4; ++frame) {
        const auto barriers = planner.before(graph, step);
        check(barriers.size() == 3, "Missing compute to compute barrier");
        check(barriers[frame % 2].oldLayout == (frame ? Layout::sampled : Layout::transfer_dst),
              "Image layout not inherited from actual previous usage");
        check(barriers.back().destination == Scope{compute, storage_read | storage_write} &&
              barriers.back().source == (frame ? Scope{compute, storage_write} : Scope{copy, transfer_write}),
              "Read-write buffer dependency was not coalesced");
        planner.finish(step);
        const auto after = planner.before(graph, sample);
        check(after.size() == 1 && after[0].side == (frame + 1) % 2 && after[0].oldLayout == Layout::general,
              "Wrong physical ping-pong side");
        check(planner.before(graph, sample).empty(), "Paused redraw changed ping-pong state");
    }
    Planner war;
    const UseOf read[]{{"ssbo", Use::storage_read, compute}};
    const UseOf write[]{{"ssbo", Use::storage_write, vertex}};
    check(war.before(graph, read).empty(), "Imported buffer read needs no memory barrier");
    check(war.before(graph, write) == std::vector<Barrier>{
        {"ssbo", 0, Kind::buffer, Layout::undefined, Layout::undefined, {compute, 0}, {vertex, storage_write}}},
        "WAR must wait for prior readers without a source access mask");
}
}

int main() try {
    orderAndValidation();
    transitions();
    persistentFrames();
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
