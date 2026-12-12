#pragma once
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <vector>

namespace vsb {
struct ShaderPathLess {
    bool operator()(const std::filesystem::path& left, const std::filesystem::path& right) const;
};

enum class ShaderStage { compute, vertex, fragment };

struct ShaderKey {
    std::filesystem::path path;
    ShaderStage stage;
    bool operator<(const ShaderKey& other) const;
};

using ShaderPaths = std::set<std::filesystem::path, ShaderPathLess>;
using ShaderDependents = std::map<std::filesystem::path, std::set<ShaderKey>, ShaderPathLess>;

std::filesystem::path shaderDependencyPath(const std::filesystem::path& path);
enum class DepfileSyntax { make, glslc };
std::vector<std::string> parseShaderDepfile(std::string_view contents, DepfileSyntax syntax);
}
