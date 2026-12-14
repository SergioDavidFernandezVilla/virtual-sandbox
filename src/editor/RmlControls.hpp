#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cctype>
#include <format>
#include <string>
#include <vector>
#include <cstdint>

namespace vsb::rml {
struct ViewportPreferences {
    bool overlays = true;
};
using Values = std::array<double, 4>;
struct Field {
    std::string group, id, label;
    Values value{};
    int count = 1;
    double step = .01, low = -1e9, high = 1e9;
    bool color = false, hdr = false;
};
struct Row {
    std::string id, title, parent;
    int visibility = -1;
    bool operator==(const Row&) const = default;
};
struct Asset {
    std::string id, title, badge;
    bool preview = false;
    bool operator==(const Asset&) const = default;
};
struct Message {
    uint64_t serial;
    int level;
    std::string text;
};
struct Choice {
    std::string menu, id, title, argument;
};
struct Panels {
    bool hub{}, dirty{}, unsaved{};
    std::vector<Asset> catalog, components;
    std::vector<Choice> choices;
    std::string assetAction, entityName;

    uint64_t generation{}, listing{}, step{};
    bool scene{}, locked{}, neural{};
    double loss{};
    std::string selection, asset, diagnostics, mcp, metrics;
    std::array<std::string, 5> status;
    std::vector<Row> tree;
    std::vector<Field> fields;
    std::vector<Asset> files, crumbs;
    std::vector<Message> logs;
    std::vector<std::pair<std::string, double>> passes;
    double total{};
};
enum class Op { select, visible, create, remove, undo, redo, preview, finish, cancel, reset, asset, open, workflow };
struct Edit {
    Op op;
    std::string id{};
    Values value{};
    uint64_t generation{}, listing{};
    std::string argument{}, extra{};
};
inline bool matches(std::string text, std::string query) {
    auto lower = [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); };
    std::ranges::transform(text, text.begin(), lower);
    std::ranges::transform(query, query.begin(), lower);
    return text.find(query) != std::string::npos;
}
inline Values hsv(Values rgb, double hue = 0) {
    auto [r, g, b, a] = rgb;
    double v = std::max({r, g, b}), d = v - std::min({r, g, b});
    if (d > 0) {
        hue = 60 * (v == r ? (g - b) / d : v == g ? 2 + (b - r) / d : 4 + (r - g) / d);
        if (hue < 0)
            hue += 360;
    }
    return {hue, v ? d / v : 0, v, a};
}
inline Values rgb(Values hsv) {
    auto [h, s, v, a] = hsv;
    auto channel = [&](double n) {
        double k = std::fmod(n + h / 60, 6.);
        return v * (1 - s * std::clamp(std::min(k, 4 - k), 0., 1.));
    };
    return {channel(5), channel(3), channel(1), a};
}
inline double intensity(Values v) {
    return std::max({1., v[0], v[1], v[2]});
}
inline std::string number(double v) {
    return std::format("{:.5g}", v);
}
struct DragFloat {
    double initial{}, value{}, step{}, low{}, high{}, distance{};
    bool dragging{};
    bool move(double dx, bool fine) {
        distance += dx;
        if (!dragging && std::abs(distance) < 3)
            return false;
        if (!dragging)
            dx = distance;
        dragging = true;
        value = std::clamp(value + dx * step * (fine ? .1 : 1.), low, high);
        return true;
    }
    bool parse(std::string_view input) {
        double v{};
        auto end = input.data() + input.size();
        auto [ptr, ec] = std::from_chars(input.data(), end, v);
        if (ec != std::errc{} || ptr != end || !std::isfinite(v))
            return false;
        value = std::clamp(v, low, high);
        return true;
    }
};
} // namespace vsb::rml
