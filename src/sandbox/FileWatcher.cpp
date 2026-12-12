#include "sandbox/FileWatcher.hpp"

namespace vsb {
FileWatcher::Stamp FileWatcher::stamp(const std::filesystem::path& path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(path, error);
    if (error)
        return {};
    const auto bytes = std::filesystem::file_size(path, error);
    return {time, error ? 0 : bytes, true};
}

void FileWatcher::watch(const std::vector<std::filesystem::path>& paths) {
    decltype(paths_) updated;
    for (const auto& input : paths) {
        const auto path = shaderDependencyPath(input);
        const auto old = paths_.find(path);
        updated.try_emplace(path, old == paths_.end() ? stamp(path) : old->second);
    }
    paths_.swap(updated);
    next_ = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
}

ShaderPaths FileWatcher::changed() {
    const auto now = std::chrono::steady_clock::now();
    if (now < next_)
        return {};
    next_ = now + std::chrono::milliseconds(200);
    ShaderPaths dirty;
    for (auto& [path, previous] : paths_) {
        const auto current = stamp(path);
        if (previous != current)
            dirty.insert(path);
        previous = current;
    }
    return dirty;
}
}
