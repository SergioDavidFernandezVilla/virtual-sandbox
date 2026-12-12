#include "core/GpuTimings.hpp"
namespace vsb {
void TimingHistory::push(TimingSample sample) {
    history_.push_back(std::move(sample));
    if (history_.size() > 30)
        history_.pop_front();
}
static GpuFrameTime named(const std::vector<std::string>& names_, const TimingSample& sample) {
    GpuFrameTime result;
    result.total = sample.total;
    for (std::size_t i = 0; i < names_.size(); ++i)
        result.passes.push_back({names_[i], sample.passes.empty() ? 0 : sample.passes.at(i),
            sample.executed.empty() || sample.executed.at(i)});
    return result;
}

GpuFrameTime TimingHistory::last(const std::vector<std::string>& names_) const {
    return history_.empty() ? named(names_, {}) : named(names_, history_.back());
}

GpuTimingSnapshot TimingHistory::snapshot(const std::vector<std::string>& names_) const {
    TimingSample average{0, std::vector<double>(names_.size()), {}};
    for (const auto& frame : history_) {
        average.total += frame.total;
        for (std::size_t i = 0; i < names_.size(); ++i)
            average.passes[i] += frame.passes[i];
    }
    if (!history_.empty()) {
        const auto count = static_cast<double>(history_.size());
        average.total /= count;
        for (auto& pass : average.passes)
            pass /= count;
    }
    return {last(names_), named(names_, average), history_.size()};
}
}
