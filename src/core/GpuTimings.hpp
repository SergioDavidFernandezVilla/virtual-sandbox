#pragma once
#include <cstddef>
#include <deque>
#include <string>
#include <vector>

namespace vsb {
struct GpuPassTime {
    std::string name;
    double ms = 0;
    bool executed = true;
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
struct TimingSample {
    double total = 0;
    std::vector<double> passes;
    std::vector<bool> executed;
};
class TimingHistory {
public:
    void push(TimingSample sample);
    double lastTotal() const { return history_.empty() ? 0 : history_.back().total; }
    GpuTimingSnapshot snapshot(const std::vector<std::string>& names) const;
    GpuFrameTime last(const std::vector<std::string>& names) const;
private:
    std::deque<TimingSample> history_;
};
inline double passFraction(double ms, double total) {
    return total > 0 ? ms / total : 0;
}
}
