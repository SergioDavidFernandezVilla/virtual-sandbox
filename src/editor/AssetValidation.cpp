#include "editor/AssetIndex.hpp"
#include "editor/AssetOps.hpp"
#include "core/PathText.hpp"
#include <nlohmann/json.hpp>
#include <toml++/toml.hpp>
#include <fstream>
#include <set>
#include <array>
#include <regex>

namespace vsb {
namespace fs = std::filesystem;
namespace {
struct Check {
    const fs::path& root;
    std::set<fs::path> checked;
    fs::path file(const fs::path& relative) {
        auto result = AssetOps::resolve(root, relative);
        if (!result || !fs::is_regular_file(result.path))
            throw std::invalid_argument("Missing or unsafe project asset: " + pathText(relative));
        if (!checked.insert(result.path).second) return result.path;
        const auto dependency = [&](std::string ref) {
            auto path = pathFromText(ref);
            if (path.has_root_path() || ref.find('\0') != std::string::npos)
                throw std::invalid_argument("Asset references must be project-local");
            file((relative.parent_path() / path).lexically_normal());
        };
        std::ifstream input(result.path, std::ios::binary);
        if (!input) throw std::runtime_error("Cannot read project asset");
        const auto kind = assetKind(relative);
        if (kind == AssetKind::model) {
            std::array<std::uint32_t,5> header{};
            input.read(reinterpret_cast<char*>(header.data()),sizeof(header));
            nlohmann::json model;
            if (header[0] == 0x46546c67) {
                if (header[4] != 0x4e4f534a || header[3] > fs::file_size(result.path))
                    throw std::invalid_argument("Invalid GLB JSON chunk");
                std::string json(header[3],0);
                input.read(json.data(),header[3]);
                model = nlohmann::json::parse(json);
            } else {
                input.clear();
                input.seekg(0);
                input >> model;
            }
            for (const auto key : {"buffers","images"})
                for (auto& part : model[key]) {
                    auto uri = part.value("uri","");
                    if (uri.empty() || uri.starts_with("data:")) continue;
                    for (auto pos = uri.find("%20"); pos != std::string::npos; pos = uri.find("%20"))
                        uri.replace(pos,3," ");
                    if (uri.find_first_of("%:") != std::string::npos)
                        throw std::invalid_argument("Unsupported external URI");
                    dependency(uri);
                }
        } else if (kind == AssetKind::scene || relative.extension() == ".toml") {
            const auto doc = toml::parse(input);
            const auto visit = [&](auto&& self, const toml::node& node) -> void {
                if (const auto* array = node.as_array())
                    for (const auto& item : *array) self(self,item);
                if (const auto* table = node.as_table())
                    for (const auto& [key, value] : *table) {
                        const auto k = key.str();
                        if (auto ref = value.value<std::string>(); ref &&
                            (k == "pipeline" || k == "path" || k == "shader" || k == "vertex" || k == "fragment" ||
                             k == "model" || k == "init_file" || k == "texture_file" || k == "hdr" || k == "sky_vertex" || k == "sky_fragment" ||
                             (k == "mesh" && assetKind(pathFromText(*ref)) == AssetKind::model)))
                            dependency(*ref);
                        self(self,value);
                    }
            };
            visit(visit, doc);
        } else if (kind == AssetKind::shader || relative.extension() == ".inc") {
            static const std::regex include(R"rx(^\s*#\s*include\s*["<]([^">]+))rx");
            std::smatch match;
            for (std::string line; std::getline(input,line);)
                if (std::regex_search(line,match,include)) dependency(match[1].str());
        }
        return result.path;
    }
};
}
fs::path checkedAsset(const fs::path& root, const fs::path& file) {
    return Check{root,{}}.file(file);
}
}
