#include "editor/ProjectManager.hpp"
#include "core/PathText.hpp"
#include "editor/AssetOps.hpp"
#include "editor/ProjectSkillSync.hpp"
#include "EmbeddedProjectTemplates.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <sstream>

namespace vsb {
namespace fs = std::filesystem;
namespace {
constexpr auto manifestName = "project.vsb.toml";
constexpr std::size_t maxRecent = 12;

void write(const fs::path& path, std::string_view text) {
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(path, std::ios::binary);
    output << text;
    output.close();
}

std::string encode(const toml::table& table) {
    std::ostringstream out;
    out << table << '\n';
    return out.str();
}

template<class Files>
void writeTemplate(const fs::path& directory, const Files& files) {
    for (const auto& file : files)
        write(directory / pathFromText(file.name), file.content);
}

void fillProject(const fs::path& root, std::string_view name, ProjectTemplate type) {
    for (const auto* directory : {".vsb", "experiments/main", "assets/textures", "assets/meshes",
                                  "assets/models", "captures"})
        fs::create_directories(root / directory);
    const auto main = root / "experiments/main";
    const auto defaultExperiment = type == ProjectTemplate::ecs_scene ?
        "experiments/main/scene.vsb.toml" : "experiments/main/experiment.toml";
    switch (type) {
    case ProjectTemplate::blank_compute:
        write(main / "experiment.toml", blankExperiment);
        write(main / "main.comp", blankShader);
        break;
    case ProjectTemplate::sdf_lab: writeTemplate(main, templates::sdf_lab); break;
    case ProjectTemplate::gpu_sim: writeTemplate(main, templates::gpu_sim); break;
    case ProjectTemplate::scene_3d: writeTemplate(main, templates::scene_3d); break;
    case ProjectTemplate::ecs_scene: writeTemplate(main, templates::ecs_scene); break;
    }
    write(root / manifestName, encode(toml::table{{"project", toml::table{
        {"name", name}, {"engine_version", "0.6.0"}, {"default_experiment", defaultExperiment}}}}));
}
}

Project ProjectManager::open(const fs::path& root) {
    const auto config = root / manifestName;
    if (!fs::is_regular_file(config))
        throw std::runtime_error("Project folder must contain project.vsb.toml.");
    const auto base = fs::canonical(root);
    const auto table = toml::parse_file(pathText(config));
    const auto name = table["project"]["name"].value_or(std::string{});
    const auto version = table["project"]["engine_version"].value_or(std::string{});
    const auto entry = table["project"]["default_experiment"].value_or(std::string{});
    if (name.find_first_not_of(" \t\r\n") == std::string::npos || version.empty() || entry.empty())
        throw std::runtime_error("Project manifest requires name, engine_version and default_experiment.");
    const auto resolved = AssetOps::resolve(base, pathFromText(entry));
    if (!resolved)
        throw std::runtime_error("Invalid default_experiment. " + resolved.error);
    if (!fs::is_regular_file(resolved.path))
        throw std::runtime_error("The project's default experiment was not found: " + entry);
    return {name, base, resolved.path};
}

Project ProjectManager::create(const fs::path& root, std::string_view name, ProjectTemplate type) {
    if (name.find_first_not_of(" \t\r\n") == std::string_view::npos)
        throw std::runtime_error("Enter a project name.");
    if (root.empty())
        throw std::runtime_error("Choose a project folder.");
    auto target = fs::absolute(root);
    if (!fs::exists(target))
        target = target.lexically_normal();
    if (fs::exists(target) && (!fs::is_directory(target) || !fs::is_empty(target)))
        throw std::runtime_error("Choose a new or empty project folder.");
    const bool created = fs::create_directories(target);
    if (!fs::create_directory(target / ".vsb"))
        throw std::runtime_error("The project folder is already in use.");
    try {
        fillProject(target, name, type);
        auto project = open(target);
        sync_project_architecture_skill(project.root);
        return project;
    } catch (...) {
        std::error_code ignored;
        for (const auto* entry : {"experiments", "assets", "captures", manifestName, ".vsb", ".agents"})
            fs::remove_all(target / entry, ignored);
        if (created)
            fs::remove(target, ignored);
        throw;
    }
}

std::vector<RecentProject> ProjectManager::recent() const {
    std::vector<RecentProject> entries;
    const auto path = configDir_ / "recent_projects.toml";
    if (!fs::exists(path))
        return entries;
    const auto table = toml::parse_file(pathText(path));
    if (const auto* list = table["projects"].as_array()) {
        for (const auto& node : *list) {
            const toml::node_view item(node);
            const auto name = item["name"].value_or(std::string{});
            const auto root = pathFromText(item["path"].value_or(std::string{}));
            if (name.empty() || root.empty())
                continue;
            std::error_code error;
            entries.push_back({name, root, item["last_opened"].value_or(std::int64_t{}),
                fs::is_regular_file(root / manifestName, error)});
        }
    }
    std::stable_sort(entries.begin(), entries.end(),
        [](const RecentProject& a, const RecentProject& b) { return a.lastOpened > b.lastOpened; });
    if (entries.size() > maxRecent)
        entries.resize(maxRecent);
    return entries;
}

void ProjectManager::remember(const Project& project) const {
    auto entries = recent();
    std::erase_if(entries, [&](const auto& item) { return item.root == project.root; });
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    entries.insert(entries.begin(), {project.name, project.root,
        std::chrono::duration_cast<std::chrono::seconds>(now).count(), true});
    if (entries.size() > maxRecent)
        entries.resize(maxRecent);
    save(entries);
}

void ProjectManager::forget(const fs::path& root) const {
    auto entries = recent();
    std::erase_if(entries, [&](const auto& item) { return item.root == root; });
    save(entries);
}

void ProjectManager::save(const std::vector<RecentProject>& entries) const {
    fs::create_directories(configDir_);
    toml::array projects;
    for (const auto& item : entries)
        projects.push_back(toml::table{{"name", item.name}, {"path", pathText(item.root)},
                                       {"last_opened", item.lastOpened}});
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    auto staging = configDir_ / ("recent-" + std::to_string(stamp));
    for (unsigned retry = 1; !fs::create_directory(staging); ++retry)
        staging = configDir_ / ("recent-" + std::to_string(stamp) + "-" + std::to_string(retry));
    const auto temporary = staging / "recent_projects.toml";
    try {
        write(temporary, encode(toml::table{{"projects", std::move(projects)}}));
        fs::rename(temporary, configDir_ / temporary.filename());
    } catch (...) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        fs::remove(staging, ignored);
        throw;
    }
    std::error_code ignored;
    fs::remove(staging, ignored);
}
}
