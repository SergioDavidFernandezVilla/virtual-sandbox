#include "editor/AssetOps.hpp"
#include "core/PathText.hpp"
#include "editor/ProjectSkillSync.hpp"
#include "editor/ProjectTemplates.hpp"
#include <algorithm>
#include <cstdio>
#include <stdexcept>

namespace vsb {
namespace fs = std::filesystem;
namespace {
AssetResult failure(std::string message) { return {std::move(message), {}}; }

template<class Operation>
AssetResult perform(Operation operation) {
    try {
        return operation();
    } catch (const std::exception& error) {
        return failure(error.what());
    }
}

bool present(const fs::path& path) {
    return fs::exists(fs::symlink_status(path));
}

AssetResult syncAfterChange(const fs::path& root, AssetResult result) {
    try {
        sync_project_architecture_skill(root);
    } catch (const std::exception& error) {
        result.error = std::string("Change applied, but project architecture skill could not be updated: ") + error.what();
    }
    return result;
}

AssetResult destination(const fs::path& root, const fs::path& parent, std::string_view name) {
    if (!AssetOps::validName(name))
        return failure("Enter a valid Windows file or folder name.");
    auto result = AssetOps::resolve(root, parent);
    if (!result)
        return result;
    if (!fs::is_directory(result.path))
        return failure("The parent folder does not exist.");
    result.path /= pathFromText(name);
    return result;
}

void writeFile(const fs::path& path, std::string_view text) {
    std::FILE* file = nullptr;
#ifdef _WIN32
    const auto opened = _wfopen_s(&file, path.c_str(), L"wbx") == 0;
#else
    file = std::fopen(path.c_str(), "wbx");
    const bool opened = file != nullptr;
#endif
    if (!opened)
        throw std::runtime_error("Cannot create file. Check the folder permissions and filename.");
    const auto written = std::fwrite(text.data(), 1, text.size(), file);
    const auto closed = std::fclose(file);
    if (written != text.size() || closed != 0) {
        std::error_code ignored;
        fs::remove(path, ignored);
        throw std::runtime_error("Could not write all template data.");
    }
}

struct TemplateFile { std::string_view extension; std::string_view text; };

TemplateFile fileTemplate(FileTemplate type) {
    switch (type) {
    case FileTemplate::ComputeShader: return {".comp", blankShader};
    case FileTemplate::VertexShader: return {".vert", R"(#version 450
layout(location = 0) in vec3 position;
void main() { gl_Position = vec4(position, 1.0); }
)"};
    case FileTemplate::FragmentShader: return {".frag", R"(#version 450
layout(location = 0) out vec4 color;
void main() { color = vec4(0.15, 0.45, 0.65, 1.0); }
)"};
    case FileTemplate::TomlManifest: return {".toml", "[scene]\nname = \"my_experiment\"\nresolution = [1280, 720]\n"};
    case FileTemplate::Experiment: return {{}, blankExperiment};
    }
    throw std::invalid_argument("Unknown file template.");
}
}

bool AssetOps::validName(std::string_view name) {
    if (name.empty() || name.back() == ' ' || name.back() == '.' ||
        name.find_first_of("<>:\"/\\|?*") != std::string_view::npos ||
        std::ranges::any_of(name, [](unsigned char c) { return c < 32; }))
        return false;
    std::string stem(name.substr(0, name.find('.')));
    while (!stem.empty() && stem.back() == ' ')
        stem.pop_back();
    for (auto& c : stem)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL" ||
        stem == "CONIN$" || stem == "CONOUT$")
        return false;
    if (stem.starts_with("COM") || stem.starts_with("LPT")) {
        const auto suffix = std::string_view(stem).substr(3);
        if ((suffix.size() == 1 && suffix[0] >= '0' && suffix[0] <= '9') ||
            suffix == "\xC2\xB9" || suffix == "\xC2\xB2" || suffix == "\xC2\xB3")
            return false;
    }
    return true;
}

AssetResult AssetOps::resolve(const fs::path& root, const fs::path& relative) {
    return perform([&]() -> AssetResult {
        if (relative.has_root_path() || !fs::is_directory(root))
            return failure("Select a path inside an existing project folder.");
        const auto base = fs::weakly_canonical(root);
        auto current = base;
        for (const auto& part : relative) {
            if (!validName(pathText(part)))
                return failure("Path contains an invalid component or leaves the project.");
            current /= part;
            const auto canonical = fs::weakly_canonical(current);
            if (fs::is_symlink(fs::symlink_status(current)) || canonical != current)
                return failure("Linked paths cannot be used for project file operations.");
        }
        return {{}, current};
    });
}

AssetResult AssetOps::create_folder(const fs::path& root, const fs::path& parent, std::string_view name) {
    return perform([&]() -> AssetResult {
        auto target = destination(root, parent, name);
        if (!target)
            return target;
        if (!fs::create_directory(target.path))
            return failure("A folder with that name already exists.");
        return syncAfterChange(root, std::move(target));
    });
}

AssetResult AssetOps::create_file_from_template(const fs::path& root, const fs::path& parent,
                                               std::string_view name, FileTemplate type) {
    return perform([&]() -> AssetResult {
        if (!validName(name))
            return failure("Enter a valid Windows file or folder name.");
        const auto file = fileTemplate(type);
        std::string filename(name);
        if (!filename.ends_with(file.extension))
            filename += file.extension;
        auto target = destination(root, parent, filename);
        if (!target)
            return target;
        if (present(target.path))
            return failure("An entry with that name already exists.");
        if (type != FileTemplate::Experiment) {
            writeFile(target.path, file.text);
            return target;
        }
        if (!fs::create_directory(target.path))
            return failure("An entry with that name already exists.");
        try {
            writeFile(target.path / "main.comp", blankShader);
            writeFile(target.path / "experiment.toml", file.text);
        } catch (...) {
            std::error_code ignored;
            fs::remove_all(target.path, ignored);
            throw;
        }
        target.path /= "experiment.toml";
        return syncAfterChange(root, std::move(target));
    });
}

AssetResult AssetOps::rename_entry(const fs::path& root, const fs::path& relative, std::string_view newName) {
    return perform([&]() -> AssetResult {
        if (relative.empty())
            return failure("The project root cannot be renamed.");
        auto source = resolve(root, relative);
        if (!source)
            return source;
        auto target = destination(root, relative.parent_path(), newName);
        if (!target || source.path == target.path)
            return target;
        if (present(target.path))
            return failure("An entry with that name already exists.");
        fs::rename(source.path, target.path);
        return syncAfterChange(root, std::move(target));
    });
}

AssetResult AssetOps::delete_entry(const fs::path& root, const fs::path& relative) {
    return perform([&]() -> AssetResult {
        if (relative.empty())
            return failure("The project root cannot be deleted.");
        auto target = resolve(root, relative);
        if (!target)
            return target;
        if (fs::remove_all(target.path) == 0)
            return failure("The entry no longer exists.");
        return syncAfterChange(root, std::move(target));
    });
}
}
