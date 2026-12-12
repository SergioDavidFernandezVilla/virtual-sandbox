#include "sandbox/ShaderDependencies.hpp"
#include <cctype>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace vsb {
namespace {
bool space(char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; }
bool drive(std::string_view text) {
    return text.size() >= 3 && std::isalpha(static_cast<unsigned char>(text[0])) && text[1] == ':' &&
        (text[2] == '/' || text[2] == '\\');
}

std::string_view prerequisites(std::string_view contents) {
    for (std::size_t i = 0; i < contents.size(); ++i) {
        if (contents[i] == '\\' && i + 1 < contents.size() && contents[i + 1] == ':')
            ++i;
        else if (contents[i] == ':' && !(i == 1 && drive(contents)))
            return contents.substr(i + 1);
    }
    return {};
}

std::vector<std::string> makePaths(std::string_view text) {
    std::vector<std::string> result;
    std::string path;
    const auto flush = [&] {
        if (!path.empty()) {
            result.push_back(std::move(path));
            path.clear();
        }
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = text[i];
        const auto next = i + 1 < text.size() ? text[i + 1] : '\0';
        if (c == '\\' && (next == '\n' || next == '\r')) {
            flush();
            ++i;
            if (next == '\r' && i + 1 < text.size() && text[i + 1] == '\n')
                ++i;
        } else if (c == '\\' && (next == ' ' || next == '\t' || next == ':' || next == '#' || next == '\\')) {
            path += text[++i];
        } else if (c == '$' && next == '$') {
            path += text[++i];
        } else if (space(c)) {
            flush();
        } else {
            path += c;
        }
    }
    flush();
    return result;
}

bool absolutePath(std::string_view text) {
    return text.starts_with('/') || text.starts_with("\\\\") || drive(text);
}

std::vector<std::string> glslcPaths(std::string_view text) {
    // glslc emits literal spaces on some SDK versions. Absolute source paths
    // give each prerequisite a recognizable start, even in those depfiles.
    while (!text.empty() && space(text.front()))
        text.remove_prefix(1);
    if (!absolutePath(text) || text.find("\\ ") != text.npos || text.find("\\\n") != text.npos ||
        text.find("\\\r\n") != text.npos)
        return makePaths(text);
    std::vector<std::string> result;
    std::size_t start = 0;
    for (std::size_t i = 0; i < text.size();) {
        if (!space(text[i])) {
            ++i;
            continue;
        }
        const auto end = i;
        while (i < text.size() && space(text[i]))
            ++i;
        if (i == text.size() || absolutePath(text.substr(i))) {
            result.emplace_back(text.substr(start, end - start));
            start = i;
        }
    }
    if (start < text.size())
        result.emplace_back(text.substr(start));
    return result;
}
}

bool ShaderPathLess::operator()(const std::filesystem::path& left, const std::filesystem::path& right) const {
#ifdef _WIN32
    const auto result = CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE);
    if (result != 0)
        return result == CSTR_LESS_THAN;
#endif
    return left < right;
}

bool ShaderKey::operator<(const ShaderKey& other) const {
    const ShaderPathLess less;
    if (less(path, other.path))
        return true;
    return !less(other.path, path) && stage < other.stage;
}

std::filesystem::path shaderDependencyPath(const std::filesystem::path& path) {
    std::error_code error;
    auto absolute = std::filesystem::absolute(path, error);
    if (error)
        absolute = path;
    auto canonical = std::filesystem::canonical(absolute, error);
    auto normalized = error ? absolute.lexically_normal() : std::move(canonical);
    return normalized.make_preferred();
}

std::vector<std::string> parseShaderDepfile(std::string_view contents, DepfileSyntax syntax) {
    const auto text = prerequisites(contents);
    return syntax == DepfileSyntax::glslc ? glslcPaths(text) : makePaths(text);
}
}
