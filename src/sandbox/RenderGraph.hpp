#pragma once
#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace vsb::rg {
enum class Kind { image, buffer, depth };
enum class Lifetime { transient, persistent, external };
enum class Use { color_write, depth_write, sampled_read, storage_read, storage_write, transfer_src, transfer_dst, depth_load };
enum class Layout { undefined, general, color, depth, sampled, transfer_src, transfer_dst, depth_readonly };
enum Stage : unsigned { compute = 1, vertex = 2, fragment = 4, color_output = 8,
    early_depth = 16, late_depth = 32, copy = 64, clear = 128 };
enum Access : unsigned { color_read = 1, color_write = 2, depth_read = 4, depth_write = 8,
    sampled_read = 16, storage_read = 32, storage_write = 64, transfer_read = 128, transfer_write = 256 };

struct Scope {
    unsigned stages = 0, access = 0;
    bool operator==(const Scope&) const = default;
};
struct Resource {
    Kind kind;
    Lifetime lifetime = Lifetime::transient;
    bool initialized = false;
    bool pingPong = false;
};
struct UseOf {
    std::string resource;
    Use use;
    unsigned stages = 0;
    bool load = false;
    bool alternate = false;
    bool blend = false;
};
struct Pass {
    std::string name, type;
    std::vector<UseOf> uses;
    std::vector<std::string> after;
};
struct Error : std::runtime_error {
    Error(std::string code, std::string pass, std::string resource, std::string message)
        : std::runtime_error(std::move(message)), code(std::move(code)), pass(std::move(pass)),
          resource(std::move(resource)) {}
    std::string code, pass, resource;
};
struct Graph {
    std::map<std::string, Resource> resources;
    std::vector<Pass> passes;
    std::vector<std::size_t> order;
    void compile();
};

struct Barrier {
    std::string resource;
    unsigned side;
    Kind kind;
    Layout oldLayout, newLayout;
    Scope source, destination;
    bool operator==(const Barrier&) const = default;
};
struct State {
    Layout layout = Layout::undefined;
    Scope writer, readers;
    unsigned layoutStages = 0;
    std::map<unsigned, unsigned> visible;
};
struct Physical {
    std::string resource;
    unsigned side = 0;
    auto operator<=>(const Physical&) const = default;
};
class Planner {
public:
    std::map<Physical, State> states;
    std::map<std::string, unsigned> current;
    std::vector<Barrier> before(const Graph& graph, std::span<const UseOf> uses);
    void finish(std::span<const UseOf> uses);
};
const char* name(Use use);
const char* name(Layout layout);
}
