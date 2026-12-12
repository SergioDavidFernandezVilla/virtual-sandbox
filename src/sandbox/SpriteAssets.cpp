#include "sandbox/Experiment.hpp"
#include "core/PathText.hpp"
#include <algorithm>

namespace vsb {
void Experiment::prepareSprite(const VulkanContext& gpu, TextureCache& cache, const SceneDocument& document,
                               const Sprite2DComponent& sprite, bool force) {
    const auto bindingId = sprite.binding();
    if (bindingId.empty())
        return;
    if (sprite.textureFile.empty()) {
        for (const auto& pass : graph_.passes)
            if (pass.type == "render_2d" && std::ranges::none_of(pass.uses, [&](const auto& use) {
                return use.resource == bindingId && use.use == rg::Use::sampled_read;
            }))
                throw std::invalid_argument("Texture is absent from 2D inputs: " + bindingId);
        return;
    }
    if (resources_.textures.contains(bindingId))
        return;
    TextureSpec spec;
    spec.path = (document.source.parent_path() / pathFromText(sprite.textureFile)).lexically_normal();
    auto candidate = graph_;
    candidate.resources.emplace(bindingId, rg::Resource{rg::Kind::image, rg::Lifetime::external, true});
    for (auto& pass : candidate.passes)
        if (pass.type == "render_2d")
            pass.uses.push_back({bindingId, rg::Use::sampled_read, rg::fragment});
    candidate.compile();
    auto texture = cache.get(gpu, spec, force);
    resources_.textures.emplace(bindingId, std::move(texture));
    graph_ = std::move(candidate);
}
}
