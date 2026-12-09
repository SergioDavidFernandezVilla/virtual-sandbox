#include "rhi/GpuProfiler.hpp"
#include "core/Report.hpp"
#include <algorithm>
#include <limits>

namespace vsb {
GpuProfiler::GpuProfiler(const VulkanContext& gpu, std::vector<std::string> names)
    : gpu_(gpu), names_(std::move(names)) {
    if (names_.size() > std::numeric_limits<std::uint32_t>::max() / 2u)
        throw std::runtime_error("Too many passes for Vulkan timestamps");
    std::uint32_t familyCount = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, nullptr);
    std::vector<VkQueueFamilyProperties> families(familyCount);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical, &familyCount, families.data());
    const auto validBits = families.at(gpu.queueFamily).timestampValidBits;
    if (validBits) {
        mask_ = validBits == 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << validBits) - 1;
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu.physical, &props);
        tickMs_ = static_cast<double>(props.limits.timestampPeriod) * 1e-6;
        capacity_ = std::max(64u, static_cast<std::uint32_t>(names_.size() * 2));
    }

    for (auto& slot : slots_) {
        slot.passes.reserve(names_.size());
        if (!capacity_)
            continue;
        VkQueryPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = capacity_;
        VK_CHECK(vkCreateQueryPool(gpu.device, &info, nullptr, &slot.pool));
        cleanup_.push([device = gpu.device, pool = slot.pool] { vkDestroyQueryPool(device, pool, nullptr); });
    }
}

void GpuProfiler::begin(std::size_t frameSlot, VkCommandBuffer commands) {
    auto& slot = slots_[frameSlot];
    slot.passes.clear();
    if (slot.pool)
        vkCmdResetQueryPool(commands, slot.pool, 0, capacity_);
}

void GpuProfiler::beginPass(std::size_t frameSlot, VkCommandBuffer commands, std::size_t index) {
    auto& slot = slots_[frameSlot];
    const auto query = static_cast<std::uint32_t>(slot.passes.size() * 2);
    slot.passes.push_back(index);
    if (slot.pool)
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.pool, query);
}

void GpuProfiler::endPass(std::size_t frameSlot, VkCommandBuffer commands) {
    const auto& slot = slots_[frameSlot];
    if (slot.pool) {
        const auto query = static_cast<std::uint32_t>(slot.passes.size() * 2 - 1);
        vkCmdWriteTimestamp2(commands, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, slot.pool, query);
    }
}

void GpuProfiler::collect(std::size_t frameSlot, Report& report) {
    const auto& slot = slots_[frameSlot];
    Sample sample{0, std::vector<double>(names_.size())};
    if (slot.pool && !slot.passes.empty()) {
        std::vector<std::uint64_t> ticks(slot.passes.size() * 2);
        VK_CHECK(vkGetQueryPoolResults(gpu_.device, slot.pool, 0, static_cast<std::uint32_t>(ticks.size()),
            ticks.size() * sizeof(std::uint64_t), ticks.data(), sizeof(std::uint64_t), VK_QUERY_RESULT_64_BIT));
        const auto duration = [&](std::uint64_t start, std::uint64_t end) {
            return static_cast<double>((end - start) & mask_) * tickMs_;
        };
        sample.total = duration(ticks.front(), ticks.back());
        for (std::size_t i = 0; i < slot.passes.size(); ++i)
            sample.passes[slot.passes[i]] = duration(ticks[i * 2], ticks[i * 2 + 1]);
    }

    for (const auto index : slot.passes) {
        auto& timing = report.passes[index];
        timing.totalMs += sample.passes[index];
        ++timing.samples;
    }
    history_.push_back(std::move(sample));
    if (history_.size() > 30)
        history_.pop_front();
}

GpuFrameTime GpuProfiler::named(const Sample& sample) const {
    GpuFrameTime result;
    result.total = sample.total;
    for (std::size_t i = 0; i < names_.size(); ++i)
        result.passes.push_back({names_[i], sample.passes.empty() ? 0 : sample.passes[i]});
    return result;
}

GpuFrameTime GpuProfiler::last() const {
    return history_.empty() ? named({}) : named(history_.back());
}

GpuTimingSnapshot GpuProfiler::snapshot() const {
    Sample average{0, std::vector<double>(names_.size())};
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
    return {last(), named(average), history_.size()};
}
}
