#pragma once
#include "scene/Components.hpp"
#include <array>
#include <filesystem>
#include <map>
#include <memory>

namespace vsb {
struct NeuralSurface {
    std::array<unsigned, 1010> packed{};
    std::array<float, 2020> weights{};
    explicit NeuralSurface(const std::filesystem::path& file);
    float distance(glm::vec3 position) const;
    float trace(const NeuralSdfComponent& n, glm::vec3 origin, glm::vec3 dir, float limit) const;
};
class SurfaceCache {
    std::map<std::filesystem::path, std::weak_ptr<const NeuralSurface>> models_;

  public:
    std::shared_ptr<const NeuralSurface> load(const std::filesystem::path& file);
    void prune();
};
using PickSurfaces = std::map<std::string, std::shared_ptr<const NeuralSurface>>;
} // namespace vsb
