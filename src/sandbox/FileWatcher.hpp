#pragma once
#include "sandbox/ShaderDependencies.hpp"
#include <chrono>
#include <filesystem>
#include <map>
#include <vector>

namespace vsb {
class FileWatcher {
public:
    void watch(const std::vector<std::filesystem::path>& paths);
    ShaderPaths changed();

private:
    struct Stamp {
        std::filesystem::file_time_type time{};
        std::uintmax_t bytes = 0;
        bool exists = false;
        bool operator==(const Stamp&) const = default;
    };

    static Stamp stamp(const std::filesystem::path& path);
    std::chrono::steady_clock::time_point next_{};
    std::map<std::filesystem::path, Stamp, ShaderPathLess> paths_;
};
}
