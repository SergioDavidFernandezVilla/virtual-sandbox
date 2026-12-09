#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace vsb {
struct GpuPassTime {
    std::string name;
    double ms = 0;
};

struct GpuFrameTime {
    double total = 0;
    std::vector<GpuPassTime> passes;
};

struct GpuTimingSnapshot {
    GpuFrameTime last;
    GpuFrameTime average;
    std::size_t samples = 0;
};
}
