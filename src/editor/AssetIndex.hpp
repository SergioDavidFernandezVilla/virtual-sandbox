#pragma once
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace vsb {
enum class AssetKind { other, scene, model, texture, shader, neural };
inline constexpr char neuralBadge[] = "MLP";
AssetKind assetKind(const std::filesystem::path& file);
std::filesystem::path checkedAsset(const std::filesystem::path& root, const std::filesystem::path& file);
struct AssetEntry { std::filesystem::path relative; bool directory; };
struct AssetListing {
    std::uint64_t generation{};
    std::map<std::filesystem::path, std::vector<AssetEntry>> folders;
    std::vector<std::filesystem::path> experiments, files, watched;
    bool inScope(const std::filesystem::path& scope, const std::filesystem::path& folder) const;
    std::vector<std::filesystem::path> filter(const std::filesystem::path& folder, std::string query) const;
};
AssetListing scanAssets(const std::filesystem::path& root, std::stop_token stop = {});
class AssetIndex {
public:
    void request(const std::filesystem::path& root);
    std::shared_ptr<const AssetListing> take();
private:
    void run(std::stop_token stop);
    std::filesystem::path root_;
    std::mutex mutex_;
    std::atomic_uint64_t revision_{0};
    std::shared_ptr<const AssetListing> ready_;
    std::stop_source scan_;
    std::jthread worker_;
};
}
