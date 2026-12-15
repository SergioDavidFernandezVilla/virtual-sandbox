#include "scene/CommandBus.hpp"
#include <stdexcept>
#include <type_traits>

namespace vsb {
namespace {
std::string_view commandLabel(const SceneOp& op) {
    return std::visit([](const auto& value) -> std::string_view {
        using T = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<T, CreateEntity>) return "Create Entity";
        if constexpr (std::is_same_v<T, DeleteEntity>) return "Delete Entity";
        if constexpr (std::is_same_v<T, ReparentEntity>) return "Reparent Entity";
        if constexpr (std::is_same_v<T, SetTransform>) return "Transform";
        if constexpr (std::is_same_v<T, SetMetadata>) return "Rename Entity";
        if constexpr (std::is_same_v<T, SetNeural>) return "Edit Neural SDF";
        if constexpr (std::is_same_v<T, SetSprite2D>) return value.value ? "Edit Sprite2D" : "Remove Sprite2D";
        if constexpr (std::is_same_v<T, SetMesh>) return value.value ? "Edit Mesh" : "Remove Mesh";
        if constexpr (std::is_same_v<T, SetLight>) return value.value ? "Edit Light" : "Remove Light";
    }, op);
}
}
void CommandBus::apply(const Snapshot& from, const Snapshot& to) {
    if (to.empty()) {
        scene_.erase(from.front().identity.id);
    } else if (from.empty()) {
        for (const auto& entity : to)
            scene_.insert(entity);
    } else {
        scene_.replace(to.front());
    }
}

CommandBus::Change CommandBus::perform(const SceneOp& op) {
    return std::visit([&](const auto& request) -> Change {
        using T = std::decay_t<decltype(request)>;
        if constexpr (std::is_same_v<T, CreateEntity>) {
            auto next = request.value;
            if (next.identity.id.empty())
                next.identity.id = scene_.availableId();
            if (next.identity.name.empty())
                next.identity.name = next.identity.id;
            if (next.neural && validateNeural_) validateNeural_(next.neural->model);
            if (next.mesh && validateMesh_)
                validateMesh_(next.mesh->mesh);
            if (next.sprite2D && validateSprite_)
                validateSprite_(*next.sprite2D);
            scene_.insert(next);
            return {{}, {std::move(next)}};
        } else {
            const auto before = scene_.entity(request.id);
            auto next = before;
            if constexpr (std::is_same_v<T, DeleteEntity>) {
                Snapshot subtree;
                for (const auto& id : scene_.orderedIds(request.id))
                    subtree.push_back(scene_.entity(id));
                scene_.erase(request.id);
                return {std::move(subtree), {}};
            } else if constexpr (std::is_same_v<T, ReparentEntity>) {
                if (before.parent == request.parent)
                    return {};
                scene_.reparent(request.id, request.parent, request.keepWorld);
                return {{before}, {scene_.entity(request.id)}};
            } else if constexpr (std::is_same_v<T, SetTransform>) {
                next.transform.position = request.position.value_or(next.transform.position);
                next.transform.rotation_deg = request.rotation.value_or(next.transform.rotation_deg);
                next.transform.scale = request.scale.value_or(next.transform.scale);
            } else if constexpr (std::is_same_v<T, SetMetadata>) {
                next.identity.name = request.name;
            } else if constexpr (std::is_same_v<T, SetSprite2D>) {
                next.sprite2D = request.value;
                if (next.sprite2D && validateSprite_)
                    validateSprite_(*next.sprite2D);
            } else if constexpr (std::is_same_v<T, SetNeural>) {
                next.neural = request.value;
                if (next.neural && validateNeural_) validateNeural_(next.neural->model);
            } else if constexpr (std::is_same_v<T, SetMesh>) {
                if (request.value) {
                    auto mesh = next.mesh.value_or(MeshComponent{});
                    const auto& edit = *request.value;
                    mesh.mesh = edit.mesh.value_or(mesh.mesh);
                    mesh.base_color = edit.color.value_or(mesh.base_color);
                    mesh.visible = edit.visible.value_or(mesh.visible);
                    mesh.material = edit.material.value_or(mesh.material);
                    validatePbrMaterial(mesh.material);
                    if (validateMesh_ && (!next.mesh || mesh.mesh != next.mesh->mesh))
                        validateMesh_(mesh.mesh);
                    next.mesh = mesh;
                } else {
                    next.mesh.reset();
                }
            } else if constexpr (std::is_same_v<T, SetLight>) {
                if (request.value) {
                    auto light = next.light.value_or(LightComponent{});
                    const auto& edit = *request.value;
                    light.type = edit.type.value_or(light.type);
                    light.color = edit.color.value_or(light.color);
                    light.intensity = edit.intensity.value_or(light.intensity);
                    light.range = edit.range.value_or(light.range);
                    light.castsShadow = edit.castsShadow.value_or(light.castsShadow);
                    light.shadowBias = edit.shadowBias.value_or(light.shadowBias);
                    light.normalBias = edit.normalBias.value_or(light.normalBias);
                    next.light = light;
                } else {
                    next.light.reset();
                }
            }
            if constexpr (!std::is_same_v<T, DeleteEntity> && !std::is_same_v<T, ReparentEntity>) {
                if (before == next)
                    return {};
                scene_.replace(next);
                return {{before}, {std::move(next)}};
            }
        }
    }, op);
}

std::vector<std::string> CommandBus::execute(const BatchCommand& ops) {
    cancelPreview();
    Entry entry;
    if (ops.size() == 1)
        entry.label = commandLabel(ops.front());
    else
        entry.label = "Batch Edit";
    entry.changes.reserve(ops.size());
    std::vector<std::string> created;
    try {
        for (const auto& op : ops) {
            auto change = perform(op);
            if (change.after.empty() && change.before.empty())
                continue;
            entry.changes.push_back(std::move(change));
            if (entry.changes.back().before.empty())
                created.push_back(entry.changes.back().after.front().identity.id);
        }
    } catch (...) {
        for (auto it = entry.changes.rbegin(); it != entry.changes.rend(); ++it)
            apply(it->after, it->before);
        throw;
    }
    if (!entry.changes.empty())
        commit(std::move(entry));
    return created;
}

void CommandBus::commit(Entry entry) {
    entry.before = current_;
    entry.after = entry.replay ? current_ : ++serial_;
    current_ = entry.after;
    redo_.clear();
    if (capacity_) {
        undo_.push_back(std::move(entry));
        if (undo_.size() > capacity_)
            undo_.pop_front();
    }
}

void CommandBus::prepareHistory(const Entry& entry, bool undoing) {
    for (const auto& change : entry.changes)
        for (const auto& entity : undoing ? change.before : change.after) {
            if (entity.neural && validateNeural_) validateNeural_(entity.neural->model);
            if (entity.mesh && validateMesh_)
                validateMesh_(entity.mesh->mesh);
            if (entity.sprite2D && validateSprite_)
                validateSprite_(*entity.sprite2D);
        }
}

bool CommandBus::undo() {
    cancelPreview();
    if (!can_undo())
        return false;
    auto& entry = undo_.back();
    prepareHistory(entry, true);
    if (entry.restore) entry.restore();
    for (auto it = entry.changes.rbegin(); it != entry.changes.rend(); ++it)
        apply(it->after, it->before);
    if (entry.render) *renderSettings_ = entry.render->first;
    current_ = entry.before;
    redo_.push_back(std::move(entry));
    undo_.pop_back();
    return true;
}

bool CommandBus::redo() {
    cancelPreview();
    if (!can_redo())
        return false;
    auto& entry = redo_.back();
    prepareHistory(entry, false);
    if (entry.replay) entry.replay();
    for (const auto& change : entry.changes)
        apply(change.before, change.after);
    if (entry.render) *renderSettings_ = entry.render->second;
    current_ = entry.after;
    undo_.push_back(std::move(entry));
    redo_.pop_back();
    return true;
}

void CommandBus::clear() {
    cancelPreview();
    undo_.clear();
    redo_.clear();
}

void CommandBus::preview(PreviewSource source, const std::string& id, const TransformComponent& transform) {
    previewEdit(source, id, SetTransform{id, transform.position, transform.rotation_deg, transform.scale}, "Transform");
}

void CommandBus::preview(PreviewSource source, const SetSprite2D& edit) {
    previewEdit(source, edit.id, edit, "Edit Sprite2D");
}

void CommandBus::preview(PreviewSource source, const SetNeural& edit) {
    previewEdit(source, edit.id, edit, "Edit Neural SDF");
}

void CommandBus::preview(PreviewSource source, const SetMesh& edit) {
    previewEdit(source, edit.id, edit, "Edit Mesh");
}

void CommandBus::preview(PreviewSource source, const SetLight& edit) {
    previewEdit(source, edit.id, edit, "Edit Light");
}

void CommandBus::previewEdit(PreviewSource source, const std::string& id, const SceneOp& op, std::string_view label) {
    if (session_ || renderPreview_) cancelPreview();
    if (preview_ && (preview_->source != source || preview_->before.identity.id != id || preview_->label != label))
        cancelPreview();
    auto change = perform(op);
    if (!preview_ && !change.before.empty())
        preview_ = Preview{source, std::move(change.before.front()), label};
}

void CommandBus::preview(PreviewSource source, const RenderSettings& value) {
    if (!renderSettings_)
        throw std::logic_error("Render settings require a scene document");
    validateRenderSettings(value);
    if (session_ || preview_ || (renderPreview_ && renderPreview_->first != source))
        cancelPreview();
    if (!renderPreview_)
        renderPreview_.emplace(source, *renderSettings_);
    *renderSettings_ = value;
}

void CommandBus::previewSession(std::string label, Action restore, Action apply) {
    if (preview_ || renderPreview_) cancelPreview();
    if (session_ && session_->label != label) finishPreview(PreviewSource::inspector);
    apply();
    if (!session_) {
        session_.emplace();
        session_->label = std::move(label);
        session_->restore = std::move(restore);
    }
    session_->replay = std::move(apply);
}

void CommandBus::finishPreview(PreviewSource source) {
    if (source == PreviewSource::inspector && session_) {
        commit(std::move(*session_));
        session_.reset();
    }
    if (renderPreview_ && renderPreview_->first == source) {
        if (renderPreview_->second != *renderSettings_) {
            Entry entry;
            entry.label = "Edit Render Settings";
            entry.render.emplace(renderPreview_->second, *renderSettings_);
            commit(std::move(entry));
        }
        renderPreview_.reset();
    }
    if (preview_ && preview_->source == source) {
        const auto value = scene_.entity(preview_->before.identity.id);
        if (value != preview_->before) {
            Entry entry;
            entry.label = preview_->label;
            entry.changes.push_back({{preview_->before}, {value}});
            commit(std::move(entry));
        }
        preview_.reset();
    }
}

void CommandBus::cancelPreview() {
    if (session_) {
        session_->restore();
        session_.reset();
    }
    if (renderPreview_) {
        *renderSettings_ = std::move(renderPreview_->second);
        renderPreview_.reset();
    }
    if (preview_) {
        scene_.replace(preview_->before);
        preview_.reset();
    }
}

void CommandBus::cancelPreview(PreviewSource source) {
    if (previewing(source))
        cancelPreview();
}
}
