#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace vsb {
enum class FileTemplate { Experiment, ComputeShader, VertexShader, FragmentShader, TomlManifest };

struct AssetResult {
    std::string error;
    std::filesystem::path path;
    explicit operator bool() const { return error.empty(); }
};

class AssetOps {
public:
    static bool validName(std::string_view name);
    static AssetResult resolve(const std::filesystem::path& root, const std::filesystem::path& relative);
    static AssetResult create_folder(const std::filesystem::path& root, const std::filesystem::path& parent,
                                     std::string_view name);
    static AssetResult create_file_from_template(const std::filesystem::path& root,
        const std::filesystem::path& parent, std::string_view name, FileTemplate type);
    static AssetResult create_scene(const std::filesystem::path& root, const std::filesystem::path& parent,
        std::string_view name, const std::filesystem::path& pipeline = {});
    static AssetResult rename_entry(const std::filesystem::path& root, const std::filesystem::path& relative,
                                    std::string_view newName);
    static AssetResult delete_entry(const std::filesystem::path& root, const std::filesystem::path& relative);
};
}
