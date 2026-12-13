#include "editor/AssetIndex.hpp"
#include "editor/AssetOps.hpp"
#include "sandbox/FileWatcher.hpp"
#include "core/PathText.hpp"
#include <algorithm>
#include <cctype>

namespace vsb {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
namespace {
std::string lower(std::string text) {
    for (auto& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}
}

AssetKind assetKind(const fs::path& file) {
    const auto name = lower(pathText(file.filename()));
    const auto ext = lower(pathText(file.extension()));
    if (name.ends_with(".vsb.toml") && name != "project.vsb.toml") return AssetKind::scene;
    if (ext == ".vsbnn") return AssetKind::neural;
    if (ext == ".glb" || ext == ".gltf") return AssetKind::model;
    if (ext == ".png" || ext == ".jpeg" || ext == ".jpg" || ext == ".hdr") return AssetKind::texture;
    if (ext == ".slang" || ext == ".glsl" || ext == ".comp" || ext == ".frag" || ext == ".vert")
        return AssetKind::shader;
    return AssetKind::other;
}

bool AssetListing::inScope(const fs::path& scope, const fs::path& folder) const {
    if (!folders.contains(folder) || (!scope.empty() && scope!="experiments")) return false;
    return scope.empty() || (!folder.empty() && *folder.begin()==scope);
}

std::vector<fs::path> AssetListing::filter(const fs::path& folder, std::string query) const {
    std::vector<fs::path> result;
    query = lower(std::move(query));
    for (const auto& file : files) {
        const auto local = file.lexically_relative(folder);
        if (!local.empty() && *local.begin() != ".." && lower(pathText(file.filename())).find(query) != std::string::npos)
            result.push_back(file);
    }
    return result;
}

AssetListing scanAssets(const fs::path& root, std::stop_token stop) {
    static std::atomic_uint64_t next{0};
    AssetListing result;
    result.generation = ++next;
    if (root.empty()) return result;
    std::vector<fs::path> pending{fs::path{}};
    while (!pending.empty() && !stop.stop_requested()) {
        const auto dir = pending.back();
        pending.pop_back();
        auto base = AssetOps::resolve(root, dir);
        if (!base) continue;
        result.watched.push_back(base.path);
        auto& entries = result.folders[dir];
        std::error_code ec;
        fs::directory_iterator it(base.path, fs::directory_options::skip_permission_denied, ec), end;
        for (; !ec && it != end && !stop.stop_requested(); it.increment(ec)) {
            const auto leaf = it->path().filename();
            const auto file = dir / leaf;
            if (leaf == ".git" || leaf == ".vsb" || !AssetOps::resolve(root, file)) continue;
            std::error_code status;
            const bool folder = it->is_directory(status);
            if (status) continue;
            entries.push_back({file,folder});
            if (folder) {
                pending.push_back(file);
            } else if (it->is_regular_file(status)) {
                const auto kind = assetKind(file);
                if (kind != AssetKind::other) result.files.push_back(file);
                if (kind == AssetKind::scene || leaf == "experiment.toml") result.experiments.push_back(file);
                if (kind != AssetKind::other || leaf == "experiment.toml") result.watched.push_back(it->path());
            }
        }
        std::ranges::sort(entries, [](const auto& a, const auto& b) {
            return a.directory != b.directory ? a.directory : a.relative < b.relative;
        });
    }
    std::ranges::sort(result.files);
    std::ranges::sort(result.experiments);
    return result;
}

void AssetIndex::request(const fs::path& root) {
    std::scoped_lock lock(mutex_);
    scan_.request_stop();
    root_ = root;
    ready_.reset();
    ++revision_;
    if (!worker_.joinable())
        worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
}

std::shared_ptr<const AssetListing> AssetIndex::take() {
    std::scoped_lock lock(mutex_);
    return std::move(ready_);
}

void AssetIndex::run(std::stop_token stop) {
    FileWatcher watcher;
    std::uint64_t seen = 0;
    using Clock = std::chrono::steady_clock;
    auto deadline = Clock::time_point::max();
    auto reconcile = deadline;
    while (!stop.stop_requested()) {
        const auto now = Clock::now();
        if (!watcher.changed().empty() && deadline == Clock::time_point::max())
            deadline = now + 250ms;
        if (seen != revision_ || now >= deadline || now >= reconcile) {
            fs::path root;
            std::stop_token scan;
            {
                std::scoped_lock lock(mutex_);
                seen = revision_;
                root = root_;
                scan_ = std::stop_source{};
                scan = scan_.get_token();
            }
            std::stop_callback shutdown(stop, [source = scan_]() mutable { source.request_stop(); });
            if (root.empty()) {
                watcher = {};
                deadline = reconcile = Clock::time_point::max();
                continue;
            }
            auto result = std::make_shared<AssetListing>(scanAssets(root, scan));
            if (seen != revision_) continue;
            if (stop.stop_requested()) break;
            watcher = {};
            watcher.watch(result->watched);
            deadline = Clock::time_point::max();
            reconcile = Clock::now() + 30s;
            std::scoped_lock lock(mutex_);
            if (seen == revision_) ready_ = std::move(result);
        }
        std::this_thread::sleep_for(50ms);
    }
}
}
