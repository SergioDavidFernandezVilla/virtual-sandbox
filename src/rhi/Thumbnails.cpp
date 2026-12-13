#include "rhi/Thumbnails.hpp"
#include "editor/AssetIndex.hpp"
#include "sandbox/AssetUpload.hpp"
#include "sandbox/GpuResources.hpp"
#include "sandbox/NeuralModel.hpp"
#include <imgui.h>
#include <backends/imgui_impl_vulkan.h>
#include <stb_image.h>
#include <algorithm>
#include <cstring>
#include <fstream>

namespace vsb {
void Thumbnails::Job::decode() {
    std::ifstream stream(checkedAsset(root, file), std::ios::binary | std::ios::ate);
    const auto length = stream.tellg();
    if (length <= 0 || length > 32 * 1024 * 1024) return;
    const int n = static_cast<int>(length);
    std::vector<stbi_uc> bytes(n);
    if (!stream.seekg(0).read(reinterpret_cast<char*>(bytes.data()), n)) return;
    if (assetKind(file) == AssetKind::neural) {
        const auto model = validateModel(std::as_bytes(std::span(bytes)));
        size = {96, 64};
        pixels.resize(96 * 64 * 4);
        const auto layers = static_cast<unsigned>(model.layers.size());
        for (unsigned i = 0; i <= layers; ++i) {
            const auto nodes = std::min(6u, i ? model.layers[i-1].outputs : model.inputs);
            for (unsigned j = 0; j < nodes; ++j) {
                const auto x = 8 + 80*i/layers, y = 32 + 5*(2*j+1) - nodes*5;
                for (unsigned v = y-3; v <= y+3; ++v)
                    for (unsigned u = x-3; u <= x+3; ++u) {
                        const std::uint32_t color = 0xffdfbf83;
                        std::memcpy(pixels.data()+4*(v*96+u), &color, 4);
                    }
            }
        }
        return;
    }
    int w{}, h{}, channels{};
    if (!stbi_info_from_memory(bytes.data(), n, &w, &h, &channels) || w <= 0 || h <= 0 ||
        int64_t(w) * h > 16 * 1024 * 1024 || std::max(w,h) > 16384) return;
    std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> decoded(
        stbi_load_from_memory(bytes.data(), n, &w, &h, &channels, 4), stbi_image_free);
    if (!decoded) return;
    const int divisor = std::max({128,w,h});
    size = {unsigned(std::max(1,w*128/divisor)), unsigned(std::max(1,h*128/divisor))};
    pixels.resize(size.width * size.height * 4);
    for (unsigned y=0; y<size.height; ++y)
        for (unsigned x=0; x<size.width; ++x) {
            const auto source = (y*h/size.height)*w + x*w/size.width;
            std::memcpy(pixels.data()+4*(y*size.width+x), decoded.get()+4*source, 4);
        }
}

Thumbnails::Thumbnails(const VulkanContext& gpu, VkSampler sampler)
    : gpu_(gpu), sampler_(sampler), worker_([this](std::stop_token stop) { run(stop); }) {}

Thumbnails::~Thumbnails() {
    worker_.request_stop();
    worker_.join();
    vkDeviceWaitIdle(gpu_.device);
}

void Thumbnails::run(std::stop_token stop) {
    std::unique_lock lock(mutex_);
    while (wake_.wait(lock, stop, [&] { return !jobs_.empty(); })) {
        if (stop.stop_requested()) return;
        auto job = std::move(jobs_.front());
        jobs_.pop_front();
        lock.unlock();
        try {
            if (!job.version.expired()) job.decode();
        } catch (const std::exception&) {
            job.pixels.clear();
        }
        lock.lock();
        if (!job.version.expired() && !job.pixels.empty()) ready_.push_back(std::move(job));
        // Failed entries keep their placeholder until refresh or eviction.
    }
}

void Thumbnails::begin(std::size_t slot) {
    slot_ = slot;
    staging_[slot].flush();
    for (auto& entry : entries_) {
        entry.use.complete(1u << slot);
        if (entry.id && entry.version.expired() && entry.use.available()) {
            entry.cleanup.flush();
            entry.id = 0;
            entry.use = {};
            entry.image = {};
        }
    }
}

Thumbnail Thumbnails::request(const std::filesystem::path& root, const std::filesystem::path& file,
                              const std::shared_ptr<const AssetListing>& version) {
    Entry* victim = nullptr;
    for (auto& entry : entries_) {
        if (entry.id && entry.file == file && entry.version.lock() == version) {
            entry.use.touch(entry.image.texture ? 1u << slot_ : 0, ++tick_);
            return entry.image;
        }
        if (entry.use.olderThan(victim ? &victim->use : nullptr))
            victim = &entry;
    }
    if (!victim) return {};
    {
        std::scoped_lock lock(mutex_);
        if (jobs_.size()+ready_.size() >= 32) return {};
        jobs_.push_back({++serial_,root,file,version,{},{}});
    }
    wake_.notify_one();
    victim->cleanup.flush();
    victim->file = file;
    victim->version = version;
    victim->image = {};
    victim->id = serial_;
    victim->use.touch(0, ++tick_);
    return {};
}

void Thumbnails::upload(VkCommandBuffer commands) {
    for (int i=0; i<2; ++i) {
        std::unique_lock lock(mutex_);
        if (ready_.empty()) return;
        auto job = std::move(ready_.front());
        ready_.pop_front();
        lock.unlock();
        auto it = std::ranges::find(entries_,job.id,&Entry::id);
        if (it == entries_.end() || job.version.expired())
            continue;
        const auto image =
            allocateImage(gpu_, it->cleanup, job.size, drawFormat,
                          VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        if (registerRml) {
            auto* bytes = reinterpret_cast<unsigned char*>(job.pixels.data());
            for (std::size_t k = 0; k < job.pixels.size(); k += 4)
                for (int c = 0; c < 3; ++c)
                    bytes[k + c] = static_cast<unsigned char>((bytes[k + c] * bytes[k + 3] + 127) / 255);
        }
        const auto buffer = stageAsset(gpu_, staging_[slot_], job.pixels);
        constexpr auto dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        std::uint64_t handle;
        if (registerRml) {
            handle = registerRml(image, it->cleanup);
        } else {
            const auto set = ImGui_ImplVulkan_AddTexture(sampler_, image.view, read);
            it->cleanup.push([set] { ImGui_ImplVulkan_RemoveTexture(set); });
            handle = (ImTextureID)set;
        }
        transition(commands, image.image, VK_IMAGE_LAYOUT_UNDEFINED, dst);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {job.size.width, job.size.height, 1};
        vkCmdCopyBufferToImage(commands, buffer, image.image, dst, 1, &copy);
        transition(commands, image.image, dst, read);
        it->use.touch(1u << slot_, ++tick_);
        it->image = {handle, float(job.size.width) / job.size.height};
    }
}
} // namespace vsb
