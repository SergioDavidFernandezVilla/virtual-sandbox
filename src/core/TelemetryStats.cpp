#include "core/TelemetryStats.hpp"
#include <algorithm>

namespace vsb {
Percentiles percentiles(std::vector<double> samples) {
    if (samples.empty())
        return {};
    std::ranges::sort(samples);
    const auto rank = [&](std::size_t percentage) { return samples[(samples.size() * percentage + 99) / 100 - 1]; };
    return {rank(50), rank(95)};
}
}
