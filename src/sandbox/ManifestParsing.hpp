#pragma once
#include "sandbox/Manifest.hpp"
#include <toml++/toml.hpp>
#include <limits>

namespace vsb::manifest_detail {
[[noreturn]] void invalid(const toml::node& node, std::string message);
const toml::node& field(const toml::table& table, std::string_view name);
const toml::table& table(const toml::node& node);
const toml::array& array(const toml::node& node);
std::string string(const toml::node& node);
double number(const toml::node& node);
template<std::size_t N>
std::array<std::uint32_t, N> dimensions(const toml::node& node) {
    const auto& values = array(node);
    if (values.size() != N)
        invalid(node, "Expected " + std::to_string(N) + " dimensions");
    std::array<std::uint32_t, N> result{};
    for (std::size_t i = 0; i < N; ++i) {
        const auto value = values[i].value_exact<std::int64_t>();
        if (!value || *value < 1 || *value > std::numeric_limits<int>::max())
            invalid(values[i], "Expected a positive dimension in range");
        result[i] = static_cast<std::uint32_t>(*value);
    }
    return result;
}

bool boolean(const toml::node& node);
std::filesystem::path relativeFile(const Manifest& manifest, const toml::node& node);
void readResources(Manifest& manifest, const toml::table& doc, const toml::table& scene);
GraphicsSpec readGraphics(const Manifest& manifest, const toml::table& node);
GraphicsSpec readGraphics2D(const toml::table& node);
void readAccesses(const Manifest& manifest, const toml::table& node, PassSpec& pass);
void compileGraph(Manifest& manifest, const SceneDocument* scene);
}
