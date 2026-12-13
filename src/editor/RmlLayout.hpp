#pragma once

#include "editor/RmlUiBridge.hpp"
#include <algorithm>
#include <cmath>

namespace vsb::rml {
struct Splits { float left = 210, right = 244, bottom = 146; };
struct Layout {
    int left, right, bottom, gap;
};
inline constexpr int minimumViewportPixels = 16;

inline Layout layout(Size size, float scale, Splits requested) {
    const auto pixels = [scale](float dp) { return static_cast<int>(std::round(dp * scale)); };
    const auto gap = std::max(1, pixels(5));
    const auto width = std::max(0, size.width - 2 * gap);
    const auto sideBudget = std::max(0, width - std::max(minimumViewportPixels, pixels(220)));
    const auto sideMinimum = std::min(pixels(126), sideBudget / 2);
    const auto left = std::clamp(pixels(requested.left), sideMinimum, sideBudget - sideMinimum);
    const auto right = std::clamp(pixels(requested.right), sideMinimum, sideBudget - left);
    const auto trayBudget = std::max(0, size.height - pixels(50 + 27 + 38) - gap -
                                       std::max(minimumViewportPixels, pixels(160)));
    const auto bottom = std::clamp(pixels(requested.bottom), std::min(pixels(64), trayBudget), trayBudget);
    return {left, right, bottom, gap};
}
}
