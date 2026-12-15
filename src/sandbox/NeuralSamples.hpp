#pragma once
#include <filesystem>
#include <vector>
#include <glm/glm.hpp>

namespace vsb {
std::vector<glm::vec4> neuralSamples(const std::filesystem::path& mesh, unsigned seed = 61);
}
