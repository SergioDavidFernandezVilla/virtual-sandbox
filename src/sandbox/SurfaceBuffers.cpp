#include "sandbox/SceneGpu.hpp"
#include "sandbox/Manifest.hpp"
#include <set>

namespace vsb {
void SceneGpu::prepareNeural(const std::string& name) {
    if (!materialLayout_)
        throw std::invalid_argument("Neural SDF requires Forward PBR");
    if (surfaces_.contains(name))
        return;
    const auto relative = shaderPathFromUtf8(name);
    if (relative.has_root_path() || relative.extension() != ".vsbnn")
        throw std::invalid_argument("Expected a relative .vsbnn path");
    surfaces_[name] = models_.load(document_.source.parent_path() / relative);
}

void SceneGpu::prepareSurfaces(const CameraUBO& camera, size_t slot, const glm::mat4& light, glm::vec4 sun,
                               unsigned lights) {
    unsigned stride = 4040;
    if (gpu_.surfaceHalf) {
        const auto alignment = unsigned(gpu_.adapterProperties.limits.minUniformBufferOffsetAlignment);
        stride = (uniformBytes + alignment - 1) & ~(alignment - 1);
    }
    auto& retired = retired_[slot];
    for (auto& b : retired)
        release(b);
    retired.clear();
    surfaces.clear();
    if (surfaces_.empty() && !instances_.handle)
        return;
    std::vector<SurfaceData> records;
    std::vector<const NeuralSurface*> models;
    std::set<std::string> active;
    auto& scene = document_.scene;
    for (const auto& id : scene.orderedIds()) {
        const auto n = scene.entity(id).neural;
        if (!n)
            continue;
        active.insert(n->model);
        prepareNeural(n->model);
        if (!n->visible)
            continue;
        auto* model = &surface(n->model);
        auto it = std::ranges::find(models, model);
        const auto offset = static_cast<unsigned>(it - models.begin()) * (stride / 4);
        if (it == models.end())
            models.push_back(model);
        const auto& w = scene.world(id);
        auto eye = glm::vec3(w.inv_world_matrix * glm::vec4(glm::vec3(camera.position_fov), 1));
        bool inside = glm::all(glm::lessThanEqual(glm::abs(eye), glm::vec3(1)));
        const auto mvp = camera.view_proj * w.world_matrix;
        for (int j = 0; j < 8; ++j) {
            auto clip = mvp * glm::vec4(j & 1 ? 1 : -1, j & 2 ? 1 : -1, j & 4 ? 1 : -1, 1);
            inside |= clip.z >= clip.w;
        }
        bool mirrored = glm::determinant(glm::mat3(w.world_matrix)) < 0;
        surfaces.push_back({id, n->shadows && glm::length(glm::vec3(sun)) > 0, inside, mirrored, offset * 4});
        const auto& m = n->material;
        records.push_back({w.world_matrix,
                           w.inv_world_matrix,
                           camera.view_proj,
                           light,
                           camera.position_fov,
                           sun,
                           m.baseColor.value_or(glm::vec4(1)),
                           glm::vec4(m.emissive.value_or(glm::vec3(0)), 0),
                           {m.metallic.value_or(0), m.roughness.value_or(.5f), n->ao, 0},
                           {n->epsilon, n->relaxation, camera.forward_near.w, 0},
                           {offset, static_cast<unsigned>(n->maxSteps), lights, mirrored ? 1u : 0u}});
    }
    auto resize = [&](Buffer& b, size_t size) {
        if (b.bytes == size)
            return;
        auto next = size ? allocate(&b == &weights_ && gpu_.surfaceHalf ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT :
                                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, size) : Buffer{};
        if (b.handle)
            retired.push_back(b);
        b = next;
    };
    resize(instances_, records.size() * sizeof(SurfaceData));
    if (!records.empty())
        upload(instances_, records.data(), instances_.bytes);
    if (models != uploaded_) {
        std::vector<unsigned> packed;
        for (auto* model : models) {
            const auto next = packed.size() + stride / 4;
            packed.insert(packed.end(), model->packed.begin(), model->packed.end());
            packed.resize(next);
        }
        resize(weights_, packed.size() * sizeof(unsigned));
        if (!packed.empty())
            upload(weights_, packed.data(), weights_.bytes);
        uploaded_ = models;
    }
    std::erase_if(surfaces_, [&](const auto& item) { return !active.contains(item.first); });
    models_.prune();
}

std::array<VkDescriptorBufferInfo, 2> SceneGpu::surfaceBuffers() const {
    return {{{instances_.handle, 0, instances_.bytes}, {weights_.handle, 0, gpu_.surfaceHalf ? uniformBytes : weights_.bytes}}};
}
} // namespace vsb
