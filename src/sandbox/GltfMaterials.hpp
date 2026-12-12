#pragma once
#include <filesystem>

namespace fastgltf { class Asset; }

namespace vsb {
struct MeshGeometry;
void loadGltfMaterials(const fastgltf::Asset& asset, const std::filesystem::path& directory, MeshGeometry& mesh);
}
