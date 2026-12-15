#pragma once
#include "scene/Scene.hpp"
#include "scene/SceneOps.hpp"
#include <deque>
#include <functional>

namespace vsb {
enum class PreviewSource { inspector, gizmo };

class CommandBus {
public:
    explicit CommandBus(Scene& scene, std::size_t capacity = 100) : scene_(scene), capacity_(capacity) {}
    std::vector<std::string> execute(const BatchCommand& ops);
    std::vector<std::string> execute(const SceneOp& op) { return execute(BatchCommand{op}); }
    bool undo();
    bool redo();
    void clear();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    std::string_view undoLabel() const { return can_undo() ? undo_.back().label : std::string_view{}; }
    std::string_view redoLabel() const { return can_redo() ? redo_.back().label : std::string_view{}; }
    std::size_t undoDepth() const { return undo_.size(); }
    std::size_t redoDepth() const { return redo_.size(); }
    bool dirty_since_save() const { return current_ != saved_; }
    void markSaved() { saved_ = current_; }

    bool previewing(PreviewSource source) const {
        return (session_ && source == PreviewSource::inspector) || (preview_ && preview_->source == source) || (renderPreview_ && renderPreview_->first == source);
    }
    void preview(PreviewSource source, const std::string& id, const TransformComponent& transform);
    void preview(PreviewSource source, const SetMesh& edit);
    void preview(PreviewSource source, const SetSprite2D& edit);
    void validateSprite(std::function<void(const Sprite2DComponent&)> fn) { validateSprite_ = std::move(fn); }
    void preview(PreviewSource source, const SetLight& edit);
    void preview(PreviewSource source, const RenderSettings& value);
    // Session-only controls participate in undo without dirtying the serialized scene.
    using Action = std::function<void()>;
    void previewSession(std::string label, Action restore, Action apply);
    void finishPreview(PreviewSource source);
    void bindRenderSettings(RenderSettings& settings) { renderSettings_ = &settings; }
    void cancelPreview();
    void cancelPreview(PreviewSource source);
    void preview(PreviewSource source, const SetNeural& edit);
    void validateNeural(std::function<void(const std::string&)> fn) { validateNeural_ = std::move(fn); }
    void validateMesh(std::function<void(const std::string&)> validate) { validateMesh_ = std::move(validate); }

private:
    using Snapshot = std::vector<SceneEntity>;
    struct Change { Snapshot before, after; };
    struct Entry {
        std::vector<Change> changes;
        Action restore, replay;
        std::optional<std::pair<RenderSettings, RenderSettings>> render;
        std::size_t before = 0, after = 0;
        std::string label;
    };
    struct Preview {
        PreviewSource source;
        SceneEntity before;
        std::string_view label;
    };
    std::function<void(const Sprite2DComponent&)> validateSprite_;
    void apply(const Snapshot& from, const Snapshot& to);
    void prepareHistory(const Entry& entry, bool undoing);
    Change perform(const SceneOp& op);
    void commit(Entry entry);
    void previewEdit(PreviewSource source, const std::string& id, const SceneOp& op, std::string_view label);

    Scene& scene_;
    std::size_t capacity_;
    std::size_t current_ = 0, saved_ = 0, serial_ = 0;
    std::deque<Entry> undo_, redo_;
    std::optional<Preview> preview_;
    std::optional<Entry> session_;
    RenderSettings* renderSettings_ = nullptr;
    std::optional<std::pair<PreviewSource, RenderSettings>> renderPreview_;
    std::function<void(const std::string&)> validateMesh_, validateNeural_;
};
}
