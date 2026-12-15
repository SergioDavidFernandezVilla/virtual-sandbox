#include "scene/Scene.hpp"
#include <entt/entity/registry.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace vsb {
struct Scene::Storage {
    entt::registry registry;
    std::unordered_map<std::string, entt::entity> ids;
    std::unordered_map<std::string, SceneBounds> bounds;
    std::size_t revision = 0;

    entt::entity find(const std::string& id) const {
        const auto entry = ids.find(id);
        if (entry == ids.end())
            throw std::invalid_argument("Unknown entity '" + id + "'");
        return entry->second;
    }
};

namespace {
template<glm::length_t N>
bool finite(const glm::vec<N, float>& value) {
    for (glm::length_t i = 0; i < N; ++i)
        if (!std::isfinite(value[i]))
            return false;
    return true;
}

void validate(const SceneEntity& e) {
    if (e.identity.id.empty() || e.identity.id.find('\0') != std::string::npos ||
        e.identity.name.find('\0') != std::string::npos)
        throw std::invalid_argument("Invalid entity id or name");
    if (!finite(e.transform.position) || !finite(e.transform.rotation_deg) || !finite(e.transform.scale) ||
        glm::any(glm::lessThan(glm::abs(e.transform.scale), glm::vec3{1e-6f})))
        throw std::invalid_argument("Transforms require finite values and nonzero scale");
    if (e.sprite2D) {
        const auto& s = *e.sprite2D;
        const bool textured = !s.texture.empty() || !s.textureFile.empty();
        if (!finite(s.size) || !finite(s.color) || !finite(s.uv) || !finite(s.end) ||
            !std::isfinite(s.radius) || !std::isfinite(s.thickness) || s.size.x <= 0 || s.size.y <= 0 ||
            s.radius < 0 || s.thickness <= 0 || s.color.a < 0 || s.color.a > 1 ||
            (s.kind == Shape2D::line && s.end == glm::vec2{0}) ||
            (!s.texture.empty() && !s.textureFile.empty()) || (s.kind == Shape2D::heatmap && !textured) ||
            (textured && s.kind != Shape2D::quad && s.kind != Shape2D::heatmap))
            throw std::invalid_argument("Invalid Sprite2D dimensions, color or texture");
    }
    if (e.mesh && (e.mesh->mesh.empty() || e.mesh->mesh.find('\0') != std::string::npos ||
        !finite(e.mesh->base_color)))
        throw std::invalid_argument("Invalid mesh name or color");
    if (e.neural) {
        const auto& n = *e.neural;
        if (e.mesh || e.sprite2D || n.model.empty() || n.model.find(char(0)) != std::string::npos ||
            n.maxSteps < 1 || n.maxSteps > 512 || !(n.epsilon > 0 && n.epsilon <= 1) ||
            !(n.relaxation > 0 && n.relaxation <= 1.5f) || !(n.ao >= 0 && n.ao <= 1))
            throw std::invalid_argument("Invalid neural_sdf model, component combination or tracing parameters");
        validatePbrMaterial(n.material);
    }
    if (e.mesh) validatePbrMaterial(e.mesh->material);
    if (e.light && (!std::isfinite(e.light->shadowBias) || !std::isfinite(e.light->normalBias) ||
                    e.light->shadowBias < 0 || e.light->normalBias < 0))
        throw std::invalid_argument("Shadow biases must be finite and nonnegative");
    if (e.light && (!finite(e.light->color) || !std::isfinite(e.light->intensity) ||
        !std::isfinite(e.light->range) || e.light->intensity < 0 || e.light->range <= 0))
        throw std::invalid_argument("Lights require finite color, nonnegative intensity and positive range");
}

template<class T>
void setOptional(entt::registry& registry, entt::entity handle, const std::optional<T>& value) {
    if (value)
        registry.emplace_or_replace<T>(handle, *value);
    else
        registry.remove<T>(handle);
}
}

Scene::Scene() : data_(std::make_unique<Storage>()) {}
Scene::~Scene() = default;
Scene::Scene(Scene&&) noexcept = default;
Scene& Scene::operator=(Scene&&) noexcept = default;

bool Scene::contains(const std::string& id) const { return data_->ids.contains(id); }
std::size_t Scene::revision() const { return data_->revision; }

SceneEntity Scene::entity(const std::string& id) const {
    const auto handle = data_->find(id);
    const auto& registry = data_->registry;
    SceneEntity result{registry.get<IdComponent>(handle), hierarchy(id).parent_id,
                       registry.get<TransformComponent>(handle), {}, {}};
    if (const auto* n = registry.try_get<NeuralSdfComponent>(handle)) result.neural = *n;
    if (const auto* mesh = registry.try_get<MeshComponent>(handle))
        result.mesh = *mesh;
    if (const auto* light = registry.try_get<LightComponent>(handle))
        result.light = *light;
    if (const auto* sprite = registry.try_get<Sprite2DComponent>(handle))
        result.sprite2D = *sprite;
    return result;
}

const HierarchyComponent& Scene::hierarchy(const std::string& id) const {
    return data_->registry.get<HierarchyComponent>(data_->find(id));
}

const WorldTransformComponent& Scene::world(const std::string& id) const {
    return data_->registry.get<WorldTransformComponent>(data_->find(id));
}

std::vector<std::string> Scene::roots() const {
    std::vector<std::string> result;
    for (const auto& [handle, identity, graph] : data_->registry.view<IdComponent, HierarchyComponent>().each())
        if (graph.parent_id.empty())
            result.push_back(identity.id);
    std::ranges::sort(result);
    return result;
}

std::vector<std::string> Scene::orderedIds(std::string_view root) const {
    auto stack = root.empty() ? roots() : std::vector<std::string>{std::string(root)};
    std::ranges::reverse(stack);
    std::vector<std::string> result;
    while (!stack.empty()) {
        auto id = std::move(stack.back());
        stack.pop_back();
        const auto& children = hierarchy(id).children_ids;
        stack.insert(stack.end(), children.rbegin(), children.rend());
        result.push_back(std::move(id));
    }
    return result;
}

std::string Scene::availableId() const {
    std::size_t index = 1;
    for (;;) {
        auto number = std::to_string(index++);
        if (number.size() < 4)
            number.insert(0, 4 - number.size(), '0');
        auto id = "ent_" + number;
        if (!contains(id))
            return id;
    }
}

void Scene::insert(const SceneEntity& e) {
    validate(e);
    const auto& id = e.identity.id;
    if (contains(id))
        throw std::invalid_argument("Duplicate entity '" + id + "'");
    if (!e.parent.empty())
        data_->find(e.parent);
    auto& registry = data_->registry;
    const auto handle = registry.create();
    data_->ids.emplace(id, handle);
    registry.emplace<IdComponent>(handle, e.identity);
    registry.emplace<HierarchyComponent>(handle);
    registry.emplace<TransformComponent>(handle, e.transform);
    registry.emplace<WorldTransformComponent>(handle);
    replace(e);
}

void Scene::erase(const std::string& id) {
    const auto parent = hierarchy(id).parent_id;
    if (!parent.empty())
        std::erase(data_->registry.get<HierarchyComponent>(data_->find(parent)).children_ids, id);
    const auto subtree = orderedIds(id);
    for (auto it = subtree.rbegin(); it != subtree.rend(); ++it) {
        data_->registry.destroy(data_->find(*it));
        data_->ids.erase(*it);
    }
    ++data_->revision;
}

void Scene::replace(const SceneEntity& e) {
    validate(e);
    auto& registry = data_->registry;
    const auto& id = e.identity.id;
    const auto handle = data_->find(id);
    auto& graph = registry.get<HierarchyComponent>(handle);
    if (e.parent != graph.parent_id) {
        for (auto ancestor = e.parent; !ancestor.empty(); ancestor = hierarchy(ancestor).parent_id)
            if (ancestor == id)
                throw std::invalid_argument("Reparenting '" + id + "' would create a cycle");
        if (!e.parent.empty()) {
            auto& children = registry.get<HierarchyComponent>(data_->find(e.parent)).children_ids;
            children.insert(std::ranges::lower_bound(children, id), id);
        }
        if (!graph.parent_id.empty())
            std::erase(registry.get<HierarchyComponent>(data_->find(graph.parent_id)).children_ids, id);
        graph.parent_id = e.parent;
        registry.get<WorldTransformComponent>(handle).dirty = true;
    }
    auto& transform = registry.get<TransformComponent>(handle);
    if (!(transform == e.transform)) {
        transform = e.transform;
        registry.get<WorldTransformComponent>(handle).dirty = true;
    }
    registry.get<IdComponent>(handle).name = e.identity.name;
    setOptional(registry, handle, e.neural);
    setOptional(registry, handle, e.mesh);
    setOptional(registry, handle, e.light);
    setOptional(registry, handle, e.sprite2D);
    ++data_->revision;
}

void Scene::reparent(const std::string& child, const std::string& parent, bool keepWorld) {
    auto value = entity(child);
    if (value.parent == parent)
        return;
    value.parent = parent;
    if (keepWorld) {
        update_world_transforms();
        const auto inverse = parent.empty() ? glm::mat4{1} : world(parent).inv_world_matrix;
        const auto local = decomposeTransform(inverse * world(child).world_matrix);
        if (!local)
            throw std::invalid_argument("Cannot preserve the world transform as local TRS");
        value.transform = *local;
    }
    replace(value);
}

void Scene::update_world_transforms() {
    auto& registry = data_->registry;
    for (const auto& id : orderedIds()) {
        const auto handle = data_->find(id);
        auto& value = registry.get<WorldTransformComponent>(handle);
        const auto& parent = registry.get<HierarchyComponent>(handle).parent_id;
        if (!value.dirty)
            continue;
        const auto local = localMatrix(registry.get<TransformComponent>(handle));
        value.world_matrix = parent.empty() ? local : world(parent).world_matrix * local;
        value.inv_world_matrix = glm::inverse(value.world_matrix);
        value.dirty = false;
        for (const auto& child : hierarchy(id).children_ids)
            registry.get<WorldTransformComponent>(data_->find(child)).dirty = true;
    }
}

void Scene::setBounds(const std::string& mesh, SceneBounds bounds) { data_->bounds[mesh] = bounds; }

std::optional<std::string> Scene::pick_entity(glm::vec3 origin, glm::vec3 direction, const PickMeshes* meshes, const Refine& refine) {
    if (!finite(origin) || !finite(direction) || direction == glm::vec3{0})
        return {};
    update_world_transforms();
    std::optional<std::string> hit;
    auto closest = std::numeric_limits<float>::infinity();
    for (const auto& id : orderedIds()) {
        const auto* mesh = data_->registry.try_get<MeshComponent>(data_->find(id));
        const auto* n = data_->registry.try_get<NeuralSdfComponent>(data_->find(id));
        if (n && n->visible && refine) {
            const auto& inv = world(id).inv_world_matrix;
            float t = refine(*n, glm::vec3(inv*glm::vec4(origin,1)), glm::vec3(inv*glm::vec4(direction,0)), closest);
            if (t < closest) { closest = t; hit = id; }
        }
        if (!mesh || !mesh->visible)
            continue;
        const auto& inverse = world(id).inv_world_matrix;
        const auto rayOrigin = glm::vec3(inverse * glm::vec4(origin, 1));
        // Keep the ray parameter in world units, including under nonuniform scale.
        const auto rayDir = glm::vec3(inverse * glm::vec4(direction, 0));
        const auto found = data_->bounds.find(mesh->mesh);
        const auto box = found == data_->bounds.end() ? SceneBounds{} : found->second;
        float enter = 0, leave = closest;
        for (glm::length_t axis = 0; axis < 3; ++axis) {
            if (rayDir[axis] == 0) {
                if (rayOrigin[axis] < box.min[axis] || rayOrigin[axis] > box.max[axis])
                    leave = -1;
                continue;
            }
            const auto a = (box.min[axis] - rayOrigin[axis]) / rayDir[axis];
            const auto b = (box.max[axis] - rayOrigin[axis]) / rayDir[axis];
            enter = std::max(enter, std::min(a, b));
            leave = std::min(leave, std::max(a, b));
        }
        if (enter > leave || enter >= closest)
            continue;
        if (meshes && meshes->contains(mesh->mesh)) {
            const auto& shape = meshes->at(mesh->mesh);
            // Two-sided Möller-Trumbore in the same ray parameter as the bounds test.
            enter = closest;
            for (size_t i = 2; i < shape.indices.size(); i += 3) {
                const auto a = shape.positions.at(shape.indices[i-2]);
                const auto u = shape.positions.at(shape.indices[i-1]) - a;
                const auto v = shape.positions.at(shape.indices[i]) - a;
                const auto p = glm::cross(rayDir, v);
                const auto det = glm::dot(u, p);
                if (std::abs(det) <= 1e-7f * glm::length(u) * glm::length(p))
                    continue;
                const auto s = rayOrigin - a;
                const float x = glm::dot(s, p) / det;
                const auto q = glm::cross(s, u);
                const float y = glm::dot(rayDir, q) / det;
                const float t = glm::dot(v, q) / det;
                if (x >= 0 && y >= 0 && x + y <= 1 && t >= 0)
                    enter = std::min(enter, t);
            }
        }
        if (enter < closest) {
            closest = enter;
            hit = id;
        }
    }
    return hit;
}
}
