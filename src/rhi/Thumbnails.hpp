#pragma once
#include "editor/Thumbnail.hpp"
#include "rhi/Frame.hpp"
#include <condition_variable>
#include <deque>
#include <array>
#include <thread>
#include <functional>

namespace vsb {
struct GpuImage;
class Thumbnails final : public ThumbnailSource {
public:
    Thumbnails(const VulkanContext& gpu, VkSampler sampler);
    using Register = std::function<std::uint64_t(const GpuImage&, DeletionQueue&)>;
    Register registerRml;
    ~Thumbnails();
    void begin(std::size_t slot);
    void upload(VkCommandBuffer commands);
    Thumbnail request(const std::filesystem::path&, const std::filesystem::path&,
                      const std::shared_ptr<const AssetListing>&) override;
private:
    struct Entry {
        std::weak_ptr<const AssetListing> version;
        std::filesystem::path file;
        std::uint64_t id{};
        ThumbnailUse use;
        Thumbnail image;
        DeletionQueue cleanup;
    };
    struct Job {
        std::uint64_t id;
        std::filesystem::path root, file;
        std::weak_ptr<const AssetListing> version;
        VkExtent2D size{};
        std::vector<std::byte> pixels;
        void decode();
    };
    void run(std::stop_token stop);
    const VulkanContext& gpu_;
    VkSampler sampler_;
    std::array<Entry,64> entries_;
    std::array<DeletionQueue, MAX_FRAMES_IN_FLIGHT> staging_;
    std::size_t slot_{};
    std::uint64_t serial_{}, tick_{};
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::deque<Job> jobs_, ready_;
    std::jthread worker_;
};
}
