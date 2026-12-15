#include "editor/RmlEditor.hpp"
#include "editor/EditorLayout.hpp"
#include "sandbox/SandboxRuntime.hpp"

namespace vsb {
bool RmlEditor::visibleGuides() const {
    return preferences_.overlays && runtime_.active() && runtime_.scene() && !runtime_.playback().active() && !viewport_.jobBusy &&
           viewport_.target.name == "final" && viewport_.renderedImage;
}

const GpuImage& RmlEditor::compose(VkCommandBuffer cmd, const GpuImage& image) {
    if (!visibleGuides() || image.image != runtime_.experiment().draw.image)
        return image;
    return render_.compose(cmd, image, runtime_.experiment(), guides_);
}

void RmlEditor::cancelDrag() {
    if (interaction_.gesture == Gesture::handle && runtime_.scene())
        runtime_.scene()->commands.cancelPreview(PreviewSource::gizmo);
    interaction_ = {};
    dragId_.clear();
}

void RmlEditor::tool(int index) {
    if (!runtime_.active() || runtime_.playback().active() || viewport_.jobBusy || leave_.pending ||
        viewport_.target.name != "final")
        return;
    if (!runtime_.scene() && index != 6)
        return;
    cancelDrag();
    if (index == 5)
        preferences_.overlays = !preferences_.overlays;
    else if (index == 4)
        gizmo_.local = !gizmo_.local;
    else if (index == 6) {
        auto& experiment = runtime_.experiment();
        experiment.camera.reset();
        if (runtime_.scene())
            experiment.view2D = runtime_.scene()->camera2D;
    } else {
        gizmo_.tool = Tool(index);
        if (index != 0)
            preferences_.overlays = true;
    }
}

void RmlEditor::refreshGuides() {
    auto& experiment = runtime_.experiment();
    const auto size = document_->inspect("viewport-image").bounds;
    const auto extent = experiment.draw.extent;
    gizmo_.setup(experiment.camera, experiment.view2D, {extent.width, extent.height},
                 glm::vec2(size.width, size.height) / scale_, experiment.hasPremultipliedOutput());
    auto& scene = runtime_.scene()->scene;
    guides_.mesh.clear();
    guides_.neural.clear();
    std::optional<Sprite2DComponent> sprite;
    if (scene.contains(scene_.selected)) {
        const auto entity = scene.entity(scene_.selected);
        if (gizmo_.flat ? (entity.sprite2D && entity.sprite2D->visible) : (!entity.mesh || entity.mesh->visible)) {
            scene.update_world_transforms();
            gizmo_.pivot(scene.world(scene_.selected).world_matrix, entity.transform);
            if (gizmo_.flat)
                sprite = entity.sprite2D;
            else if (entity.neural && entity.neural->visible) guides_.neural = scene_.selected;
            else if (entity.mesh && experiment.sceneGpu())
                guides_.mesh = entity.mesh->mesh;
        }
    }
    const int active = interaction_.gesture == Gesture::idle ? hover_ : interaction_.handle;
    hover_ = guides_.build(gizmo_, pointer_, active, sprite ? &*sprite : nullptr);
}

void RmlEditor::pointer(rml::ViewInput input) {
    using rml::Pointer;
    if (input.event == Pointer::cancel || !runtime_.active() || viewport_.jobBusy || leave_.pending ||
        scene_.generation != runtime_.generation()) {
        cancelDrag();
        return;
    }
    if (input.event == Pointer::move && input.button < 0 && !visibleGuides())
        return;
    const auto size = document_->inspect("viewport-image").bounds;
    if (size.width <= 0 || size.height <= 0)
        return;
    const glm::vec2 uv(input.uv.x, input.uv.y);
    const auto point = uv * glm::vec2(size.width, size.height) / scale_;
    pointer_ = input.inside ? point : glm::vec2(-100);
    auto& exp = runtime_.experiment();
    const glm::vec2 extent(exp.draw.extent.width, exp.draw.extent.height);
    const bool flat = exp.hasPremultipliedOutput();
    auto& state = interaction_;
    auto* doc = runtime_.scene();
    const bool editable = doc && !runtime_.playback().active() && viewport_.target.name == "final";
    if (input.event == Pointer::wheel) {
        if (flat)
            zoomAt(exp.view2D, extent, uv, input.wheel);
        else
            camera({}, false, input.wheel);
        return;
    }
    if (input.event == Pointer::down) {
        if (visibleGuides())
            refreshGuides();
        state.press(point, input.button == 0 ? hover_ : -1, input.button != 0 || input.pan, !visibleGuides());
        dragGeneration_ = runtime_.generation();
        if (state.gesture == Gesture::hud) {
            const auto index = state.handle - 10;
            exp.camera.update(alignedCamera(exp.camera.state(), index / 2, index % 2 ? -1.f : 1.f));
        } else if (state.gesture == Gesture::handle && editable) {
            drag_ = gizmo_;
            dragId_ = scene_.selected;
            inverseParent_ = parentLocal(doc->scene, doc->scene.entity(dragId_).parent, glm::mat4(1));
        }
        return;
    }
    if (state.gesture == Gesture::idle)
        return;
    if (dragGeneration_ != runtime_.generation() ||
        (state.gesture == Gesture::handle &&
         (!editable || !visibleGuides() || dragId_ != scene_.selected || !doc->scene.contains(dragId_)))) {
        cancelDrag();
        return;
    }
    if (input.event == Pointer::move) {
        state.motion(point);
        if (state.gesture == Gesture::camera) {
            auto delta = point - state.last;
            if (flat)
                exp.view2D.pos -=
                    delta * glm::vec2(1, -1) * extent * scale_ / glm::vec2(size.width, size.height) / exp.view2D.zoom;
            else
                camera({delta.x, delta.y}, state.pan, 0);
            state.last = point;
        } else if (state.gesture == Gesture::handle) {
            const auto value = drag_.transform(state.handle, state.start, point, inverseParent_);
            if (value)
                scene_.edit([&](CommandBus& bus) { bus.preview(PreviewSource::gizmo, dragId_, *value); });
            else
                notice_ = "Transform unavailable at this angle or parent scale";
        }
    } else if (input.event == Pointer::up) {
        if (state.gesture == Gesture::handle)
            doc->commands.finishPreview(PreviewSource::gizmo);
        else if (state.gesture == Gesture::pending && input.inside && editable) {
            if (flat)
                scene_.select(pickSprite(doc->scene, worldPoint(exp.view2D, extent, uv)));
            else {
                const auto ray = exp.camera.screen_to_ray(uv, extent.x / extent.y);
                scene_.select(
                    doc->scene.pick_entity(ray.origin, ray.direction, &exp.sceneGpu()->pickMeshes(),
                    [&](const NeuralSdfComponent& n, glm::vec3 o, glm::vec3 d, float limit) {
                        return exp.sceneGpu()->surface(n.model).trace(n,o,d,limit);
                    }).value_or(""));
            }
        }
        state = {};
    }
}
} // namespace vsb
