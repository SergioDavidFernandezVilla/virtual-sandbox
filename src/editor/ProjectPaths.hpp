#pragma once
#include <filesystem>

namespace vsb {
std::filesystem::path editorConfigDir(const std::filesystem::path& overrideDir);
}
