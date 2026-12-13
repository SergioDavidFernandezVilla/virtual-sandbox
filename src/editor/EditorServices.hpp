#pragma once
#include "editor/AssetIndex.hpp"
#include "editor/SceneEditor.hpp"
namespace vsb {
class Experiment;
std::vector<std::filesystem::path> experiments();
bool compatible(const Experiment &, AssetKind);
void assign(SceneEditor &, const std::filesystem::path &, bool);
} // namespace vsb
