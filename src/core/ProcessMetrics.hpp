#pragma once
#include <cstdint>
#include <optional>

namespace vsb {
struct ProcessMetrics {
    std::optional<std::uint64_t> rssBytes;
    std::optional<double> cpuMs;
};
ProcessMetrics sampleProcess();
}
