#include "editor/ProjectSkillSync.hpp"
#include "core/PathText.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace vsb {
namespace fs = std::filesystem;
namespace {
constexpr std::string_view startMarker = "<!-- AUTO-ARCH:START -->";
constexpr std::string_view endMarker = "<!-- AUTO-ARCH:END -->";
constexpr std::string_view initialSkill = R"(---
name: project-architecture
description: Folder map for a virtualSandbox project. Read it before looking for experiments, assets, or captures.
---

# Project architecture

- `experiments/` contains manifests and shaders.
- `assets/` contains textures, meshes, and models.
- `captures/` contains editor captures.

<!-- AUTO-ARCH:START -->
<!-- AUTO-ARCH:END -->
)";

void ensureLocalDirectory(const fs::path& directory) {
    const auto status = fs::symlink_status(directory);
    if (fs::is_symlink(status) || (fs::exists(status) && fs::canonical(directory) != directory))
        throw std::runtime_error("Project skill path cannot contain linked directories.");
    fs::create_directory(directory);
}

std::string directoryLabel(const fs::path& directory) {
    std::string label;
    for (const char character : pathText(directory.filename())) {
        switch (character) {
        case '\r': label += "\\r"; break;
        case '\n': label += "\\n"; break;
        case '\t': label += "\\t"; break;
        default: label += character; break;
        }
    }
    return label;
}

void appendDirectories(std::string& tree, const fs::path& parent, std::size_t indent,
                       std::string_view newline) {
    std::vector<fs::path> children;
    for (const auto& entry : fs::directory_iterator(parent)) {
        const auto& path = entry.path();
        if (path.filename() != ".git" && path.filename() != ".vsb" &&
            fs::is_directory(entry.symlink_status()) && fs::canonical(path) == path)
            children.push_back(path);
    }
    std::ranges::sort(children);
    for (const auto& path : children) {
        tree.append(indent, ' ');
        tree += directoryLabel(path) + '/';
        tree += newline;
        appendDirectories(tree, path, indent + 2, newline);
    }
}

std::string readSkill(const fs::path& skill) {
    std::ifstream input(skill, std::ios::binary);
    if (!input)
        throw std::runtime_error("Cannot read the project architecture skill.");
    input.exceptions(std::ios::badbit);
    return {std::istreambuf_iterator<char>(input), {}};
}

void writeSkill(const fs::path& skill, std::string_view contents) {
    const auto stamp = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    auto staging = skill.parent_path() / (".sync-arch-" + stamp);
    for (unsigned retry = 1; !fs::create_directory(staging); ++retry)
        staging = skill.parent_path() / (".sync-arch-" + stamp + "-" + std::to_string(retry));
    const auto temporary = staging / skill.filename();
    std::error_code ignored;
    try {
        std::ofstream output;
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output.open(temporary, std::ios::binary);
        output << contents;
        output.close();
        fs::rename(temporary, skill);
    } catch (...) {
        fs::remove(temporary, ignored);
        fs::remove(staging, ignored);
        throw;
    }
    fs::remove(staging, ignored);
}
}

void sync_project_architecture_skill(const fs::path& project_root) {
    static std::mutex mutex;
    const std::scoped_lock lock(mutex);
    const auto root = fs::canonical(project_root);
    const auto agents = root / ".agents";
    const auto skills = agents / "skills";
    const auto directory = skills / "project-architecture";
    for (const auto& path : {agents, skills, directory})
        ensureLocalDirectory(path);

    const auto skill = directory / "SKILL.md";
    const auto status = fs::symlink_status(skill);
    const bool exists = fs::exists(status);
    if (exists && !fs::is_regular_file(status))
        throw std::runtime_error("Project architecture skill must be a regular file.");
    const std::string original = exists ? readSkill(skill) : std::string(initialSkill);
    std::size_t body = std::string::npos;
    std::size_t end = std::string::npos;
    std::string_view newline = "\n";
    const std::string_view text(original);
    for (std::size_t offset = 0; offset < text.size();) {
        const auto eol = text.find('\n', offset);
        auto line = text.substr(offset, eol == text.npos ? eol : eol - offset);
        const bool crlf = line.ends_with('\r');
        if (crlf)
            line.remove_suffix(1);
        if (line == startMarker && body == text.npos && end == text.npos && eol != text.npos) {
            body = eol + 1;
            newline = crlf ? "\r\n" : "\n";
        } else if (line == endMarker && body != text.npos && end == text.npos) {
            end = offset;
        } else if (line == startMarker || line == endMarker) {
            throw std::runtime_error("Project architecture skill requires one ordered pair of AUTO-ARCH markers.");
        }
        if (eol == text.npos)
            break;
        offset = eol + 1;
    }
    if (end == text.npos)
        throw std::runtime_error("Project architecture skill requires one ordered pair of AUTO-ARCH markers.");

    auto updated = original.substr(0, body);
    updated += newline;
    updated += "    ./";
    updated += newline;
    appendDirectories(updated, root, 6, newline);
    updated += newline;
    updated += text.substr(end);
    if (!exists || updated != original)
        writeSkill(skill, updated);
}
}
