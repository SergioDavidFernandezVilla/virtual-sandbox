#pragma once
#include "core/GpuTimings.hpp"
#include "rhi/Frame.hpp"
#include <array>
#include <deque>

namespace vsb {
struct Report;

class GpuProfiler {
public:
    GpuProfiler(const VulkanContext& gpu, std::vector<std::string> names);
    void begin(std::size_t frameSlot, VkCommandBuffer commands);
    void beginPass(std::size_t frameSlot, VkCommandBuffer commands, std::size_t index);
    void endPass(std::size_t frameSlot, VkCommandBuffer commands);
    void collect(std::size_t frameSlot, Report& report);
    GpuFrameTime last() const;
    GpuTimingSnapshot snapshot() const;

private:
    struct Slot {
        VkQueryPool pool = VK_NULL_HANDLE;
        std::vector<std::size_t> passes;
    };
    struct Sample {
        double total = 0;
        std::vector<double> passes;
    };

    GpuFrameTime named(const Sample& sample) const;
    const VulkanContext& gpu_;
    std::vector<std::string> names_;
    std::array<Slot, MAX_FRAMES_IN_FLIGHT> slots_;
    std::deque<Sample> history_;
    std::uint32_t capacity_ = 0;
    std::uint64_t mask_ = 0;
    double tickMs_ = 0;
    DeletionQueue cleanup_;
};
}
