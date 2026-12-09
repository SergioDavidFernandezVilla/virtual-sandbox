#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace vsb {
inline std::string pathText(const std::filesystem::path& path) {
    const auto utf8 = path.generic_u8string();
    return {utf8.begin(), utf8.end()};
}

inline std::filesystem::path pathFromText(std::string_view text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
}
