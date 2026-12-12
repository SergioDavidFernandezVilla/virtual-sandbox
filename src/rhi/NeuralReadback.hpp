#pragma once
#include "core/NeuralMetrics.hpp"
#include "rhi/Frame.hpp"
#include <array>

namespace vsb {
class NeuralReadback {
public:
    explicit NeuralReadback(const VulkanContext& gpu);
    void copy(VkCommandBuffer commands, std::size_t slot, VkBuffer summary) const;
    NeuralMetrics collect(std::size_t slot) const;
private:
    struct Slot {
        VkBuffer buffer{};
        VmaAllocation allocation{};
        void* mapped{};
    };
    VmaAllocator allocator_;
    std::array<Slot, MAX_FRAMES_IN_FLIGHT> slots_;
    DeletionQueue cleanup_;
};
}
