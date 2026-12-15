#include "editor/RmlEditor.hpp"
#include "editor/EditorServices.hpp"
#include "core/PathText.hpp"
#include "sandbox/SandboxRuntime.hpp"
namespace vsb {
using namespace rml;
void RmlEditor::operations(Panels &p) {
    auto *doc = scene_.document;
    auto &exp = runtime_.experiment();
    auto choice = [&](std::string category, std::string key, std::string label, std::string arg = {}) {
        p.choices.push_back({category, key, label, arg});
    };
    auto button = [&](std::string key, std::string label) { p.components.push_back({key, label, {}}); };
    if (assetKind(asset_) == AssetKind::scene || asset_.filename() == "experiment.toml")
        p.assetAction = "open";
    if (!p.scene)
        return;
    if (compatible(exp, assetKind(asset_)) && (assetKind(asset_) != AssetKind::model || exp.sceneGpu()))
        p.assetAction = p.asset;
    OptionsKey current{p.generation, p.listing, doc->scene.revision(), p.selection};
    if (current == optionsKey_) {
        p.choices = choices_;
        p.components = components_;
        p.entityName = entityName_;
        return;
    }
    choice("create", "create-empty", "Empty");
    choice("create", "create-directional", "Directional light");
    choice("create", "create-point", "Point light");
    choice("create", "create-sprite", "Sprite2D");
    auto id = scene_.selected;
    SceneEntity item;
    if (!id.empty()) {
        item = doc->scene.entity(id);
        p.entityName = item.identity.name;
        choice("parents", "parent", "Root");
        auto subtree = doc->scene.orderedIds(id);
        for (auto &row : p.tree)
            if (std::ranges::find(subtree, row.id) == subtree.end())
                choice("parents", "parent", row.title + " / " + row.id, row.id);
        if (!item.light)
            choice("add", "add-light", "Light");
        else {
            button("light-type", item.light->type == LightComponent::Point ? "Point" : "Directional");
            if (item.light->type == LightComponent::Directional)
                button("light-shadow", item.light->castsShadow ? "Shadows on" : "Shadows off");
            button("remove-light", "Remove Light");
        }
        if (!item.sprite2D)
            choice("add", "add-sprite", "Sprite2D");
        else {
            auto &sprite = *item.sprite2D;
            button("sprite-visible", sprite.visible ? "Visible" : "Hidden");
            button("shapes", shapeNames2D[int(sprite.kind)]);
            for (auto shape : shapeNames2D)
                if (std::string_view(shape) != "heatmap" || !sprite.binding().empty())
                    choice("shapes", "shape", shape, shape);
            button("textures", sprite.binding().empty() ? "Texture..." : sprite.binding());
            for (auto &pass : exp.graph().passes)
                if (pass.type == "render_2d") {
                    for (auto &use : pass.uses)
                        if (use.use == rg::Use::sampled_read)
                            choice("textures", "binding", use.resource, use.resource);
                    break;
                }
            if (!sprite.binding().empty())
                choice("textures", "clear-texture", "Clear texture");
            button("flip-x", "Flip X");
            button("flip-y", "Flip Y");
            button("remove-sprite", "Remove Sprite");
        }
        if (item.neural) {
            button("models", item.neural->model);
            button("neural-visible", item.neural->visible ? "Visible" : "Hidden");
            button("neural-shadow", item.neural->shadows ? "Cast shadows: on" : "Cast shadows: off");
            button("remove-neural", "Remove Neural SDF");
        }
        if (item.mesh) {
            button("models", item.mesh->mesh);
            button("mesh-visible", item.mesh->visible ? "Visible" : "Hidden");
            auto &m = item.mesh->material;
            auto factor = [&](std::string key, bool on) { button("override-" + key, (on ? "- " : "+ ") + key); };
            factor("Albedo", m.baseColor.has_value());
            factor("Metallic", m.metallic.has_value());
            factor("Roughness", m.roughness.has_value());
            factor("Emissive", m.emissive.has_value());
            button("remove-mesh", "Remove Mesh");
        }
    }
    if (scene_.assets)
        for (auto &file : scene_.assets->files) {
            auto kind = assetKind(file);
            if (!compatible(exp, kind))
                continue;
            auto name = pathText(file);
            if (kind == AssetKind::neural && exp.sceneGpu() && exp.sceneGpu()->materialLayout()) {
                choice("create", "instantiate", "Neural SDF / " + name, name);
                if (!item.mesh && !item.sprite2D)
                    choice(item.neural ? "models" : "add", "assign", "Neural SDF / " + name, name);
            } else if (kind == AssetKind::model && exp.sceneGpu()) {
                choice("create", "instantiate", "Mesh / " + name, name);
                choice(item.mesh ? "models" : "add", "assign", "Mesh / " + name, name);
            } else if (kind == AssetKind::texture)
                choice("textures", "assign", name, name);
        }
    choices_ = p.choices;
    components_ = p.components;
    entityName_ = p.entityName;
    optionsKey_ = std::move(current);
}
void RmlEditor::operation(const Edit &event) {
    auto &doc = *scene_.document;
    auto &bus = doc.commands;
    auto id = scene_.selected;
    auto &op = event.id;
    auto &arg = event.argument;
    if (op == "instantiate" || op == "assign") {
        if (!scene_.assets || scene_.assets->generation != event.listing)
            return;
        auto file = checkedAsset(scene_.assetRoot, pathFromText(arg));
        if (compatible(runtime_.experiment(), assetKind(file)))
            assign(scene_, file, op == "instantiate");
        return;
    }
    if (op.starts_with("create-")) {
        SceneEntity item;
        item.identity = {doc.scene.availableId(), "New entity"};
        if (op == "create-sprite") {
            item.identity.name = "Sprite2D";
            item.sprite2D.emplace().size = {64, 64};
        }
        if (op == "create-point" || op == "create-directional") {
            item.identity.name = op == "create-point" ? "Point light" : "Directional light";
            item.light.emplace().type = op == "create-point" ? LightComponent::Point : LightComponent::Directional;
        }
        bus.execute(CreateEntity{item});
        scene_.select(item.identity.id);
        return;
    }
    if (op == "camera") {
        scene_.select({});
        return;
    }
    if (id.empty() || !doc.scene.contains(id))
        return;
    auto item = doc.scene.entity(id);
    if (op == "rename" && !arg.empty())
        bus.execute(SetMetadata{id, arg});
    if (op == "duplicate")
        scene_.select(bus.execute(duplicateSubtree(doc.scene, id)).front());
    if (op == "parent")
        bus.execute(ReparentEntity{id, arg, true});
    if (op == "add-light" && !item.light)
        bus.execute(SetLight{id, LightEdit{}});
    if (op == "remove-light")
        bus.execute(SetLight{id, {}});
    if (op == "remove-neural") bus.execute(SetNeural{id, {}});
    if (op == "neural-visible" || op == "neural-shadow") {
        auto n = doc.scene.entity(id).neural.value();
        if (op == "neural-shadow") n.shadows = !n.shadows;
        else n.visible = !n.visible;
        bus.execute(SetNeural{id, n});
    }
    if (op == "remove-mesh")
        bus.execute(SetMesh{id, {}});
    if (op == "remove-sprite")
        bus.execute(SetSprite2D{id, {}});
    if (op == "add-sprite" && !item.sprite2D) {
        Sprite2DComponent sprite;
        sprite.size = {64, 64};
        bus.execute(SetSprite2D{id, sprite});
    }
    if (item.light && (op == "light-type" || op == "light-shadow")) {
        LightEdit change{};
        if (op == "light-shadow")
            change.castsShadow = !item.light->castsShadow;
        else
            change.type =
                item.light->type == LightComponent::Point ? LightComponent::Directional : LightComponent::Point;
        bus.execute(SetLight{id, change});
    }
    if (item.mesh && op == "mesh-visible")
        bus.execute(SetMesh{id, MeshEdit{{}, {}, !item.mesh->visible}});
    if (item.mesh && op.starts_with("override-")) {
        auto m = item.mesh->material;
        auto toggle = [](auto &value, auto initial) {
            if (value)
                value.reset();
            else
                value = initial;
        };
        if (op == "override-Albedo")
            toggle(m.baseColor, item.mesh->base_color);
        if (op == "override-Metallic")
            toggle(m.metallic, 1.f);
        if (op == "override-Roughness")
            toggle(m.roughness, 1.f);
        if (op == "override-Emissive")
            toggle(m.emissive, glm::vec3(0));
        bus.execute(SetMesh{id, MeshEdit{{}, {}, {}, m}});
    }
    if (auto s = item.sprite2D) {
        if (op == "sprite-visible")
            s->visible = !s->visible;
        if (op == "binding") {
            s->texture = arg;
            s->textureFile.clear();
            s->kind = Shape2D::quad;
        }
        if (op == "shape")
            for (unsigned i = 0; i < std::size(shapeNames2D); ++i)
                if (arg == shapeNames2D[i])
                    s->kind = Shape2D(i);
        if (op == "clear-texture" || (op == "shape" && s->kind != Shape2D::quad && s->kind != Shape2D::heatmap)) {
            s->texture.clear();
            s->textureFile.clear();
            if (s->kind == Shape2D::heatmap)
                s->kind = Shape2D::quad;
        }
        if (op == "flip-x")
            std::swap(s->uv.x, s->uv.z);
        if (op == "flip-y")
            std::swap(s->uv.y, s->uv.w);
        if (*s != *item.sprite2D)
            bus.execute(SetSprite2D{id, *s});
    }
}
} // namespace vsb
