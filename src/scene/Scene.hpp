#pragma once
#include "scene/Components.hpp"
#include <memory>
#include <functional>
#include <map>
#include <cstdint>
#include <string_view>

namespace vsb {
struct PickMesh {
    std::vector<glm::vec3> positions;
    std::vector<std::uint32_t> indices;
};
using PickMeshes = std::map<std::string, PickMesh>;

class Scene {
public:
    Scene();
    ~Scene();
    Scene(Scene&&) noexcept;
    Scene& operator=(Scene&&) noexcept;

    bool contains(const std::string& id) const;
    SceneEntity entity(const std::string& id) const;
    const HierarchyComponent& hierarchy(const std::string& id) const;
    const WorldTransformComponent& world(const std::string& id) const;
    std::vector<std::string> orderedIds(std::string_view root = {}) const;
    std::vector<std::string> roots() const;
    std::string availableId() const;

    void insert(const SceneEntity& entity);
    void erase(const std::string& id);
    void replace(const SceneEntity& entity);
    void reparent(const std::string& child, const std::string& parent, bool keepWorld = false);
    void update_world_transforms();
    void setBounds(const std::string& mesh, SceneBounds bounds);
    using Refine = std::function<float(const NeuralSdfComponent&, glm::vec3, glm::vec3, float)>;
    std::optional<std::string> pick_entity(glm::vec3 origin, glm::vec3 direction,
                                           const PickMeshes* meshes = nullptr, const Refine& refine = {});
    std::size_t revision() const;

private:
    struct Storage;
    std::unique_ptr<Storage> data_;
};
}
