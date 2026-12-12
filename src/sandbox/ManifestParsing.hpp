#pragma once
#include "sandbox/Manifest.hpp"
#include <toml++/toml.hpp>

namespace vsb::manifest_detail {
[[noreturn]] void invalid(const toml::node& node, std::string message);
const toml::node& field(const toml::table& table, std::string_view name);
const toml::table& table(const toml::node& node);
const toml::array& array(const toml::node& node);
std::string string(const toml::node& node);
double number(const toml::node& node);
bool boolean(const toml::node& node);
std::filesystem::path relativeFile(const Manifest& manifest, const toml::node& node);
void readResources(Manifest& manifest, const toml::table& doc, const toml::table& scene);
GraphicsSpec readGraphics(const Manifest& manifest, const toml::table& node);
GraphicsSpec readGraphics2D(const toml::table& node);
void readAccesses(const Manifest& manifest, const toml::table& node, PassSpec& pass);
void compileGraph(Manifest& manifest, const SceneDocument* scene);
}
