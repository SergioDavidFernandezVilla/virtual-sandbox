#pragma once
#include "editor/ProjectTemplates.hpp"
#include <cstdint>
#include <filesystem>
#include <vector>
#include <string>

namespace vsb {
struct Project {
    std::string name;
    std::filesystem::path root;
    std::filesystem::path defaultExperiment;
};

struct RecentProject {
    std::string name;
    std::filesystem::path root;
    std::int64_t lastOpened;
    bool available;
};

class ProjectManager {
public:
    explicit ProjectManager(std::filesystem::path configDir) : configDir_(std::move(configDir)) {}
    static Project open(const std::filesystem::path& root);
    static Project create(const std::filesystem::path& root, std::string_view name, ProjectTemplate type);
    std::vector<RecentProject> recent() const;
    void remember(const Project& project) const;
    void forget(const std::filesystem::path& root) const;
    const std::filesystem::path& configDir() const { return configDir_; }

private:
    void save(const std::vector<RecentProject>& entries) const;
    std::filesystem::path configDir_;
};
}
