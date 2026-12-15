#include "editor/RmlEditor.hpp"
#include "sandbox/SandboxRuntime.hpp"

namespace vsb {
using namespace rml;
namespace {
template <int N> Values values(glm::vec<N, float> v) {
    Values result{};
    for (int i = 0; i < N; ++i)
        result[i] = v[i];
    return result;
}
constexpr auto source = PreviewSource::inspector;
template <class T, class Apply> void session(CommandBus &bus, const std::string &id, T before, T after, Apply apply) {
    if (before != after)
        bus.previewSession(id, [=] { apply(before); }, [=] { apply(after); });
}

void entityFields(std::vector<Field> &fields, SceneEditor &editor, const Edit *change) {
    if (!editor.document || editor.selected.empty())
        return;
    auto e = editor.document->scene.entity(editor.selected);
    auto &bus = editor.history();
    const auto id = e.identity.id;
    auto field = [&](Field f) {
        const bool changed = change && f.id == change->id && f.value != change->value;
        fields.push_back(std::move(f));
        return changed;
    };
    const auto v = change ? change->value : Values{};
    const glm::vec3 xyz(v[0], v[1], v[2]);
    const glm::vec4 rgba(xyz, v[3]);
    auto &t = e.transform;
    if (field({"Transform", "transform-position", "Position", values(t.position), 3})) {
        t.position = xyz;
        bus.preview(source, id, t);
    }
    if (field({"Transform", "transform-rotation", "Rotation", values(t.rotation_deg), 3, .25})) {
        t.rotation_deg = xyz;
        bus.preview(source, id, t);
    }
    if (field({"Transform", "transform-scale", "Scale", values(t.scale), 3})) {
        t.scale = xyz;
        bus.preview(source, id, t);
    }
    if (e.mesh || e.neural) {
        auto m = e.mesh ? e.mesh->material : e.neural->material;
        if (e.neural) {
            auto n = *e.neural;
            if (field({"Neural SDF", "neural-steps", "Max steps", {double(n.maxSteps)}, 1, 1, 1, 512}))
                n.maxSteps = int(v[0]);
            if (field({"Neural SDF", "neural-epsilon", "Hit epsilon", {n.epsilon}, 1, .0001, .00001, 1}))
                n.epsilon = xyz.x;
            if (field({"Neural SDF", "neural-relaxation", "Step relaxation", {n.relaxation}, 1, .01, .01, 1.5}))
                n.relaxation = xyz.x;
            if (field({"Neural SDF", "neural-ao", "AO", {n.ao}, 1, .01, 0, 1})) n.ao = xyz.x;
            if (n != *e.neural) bus.preview(source, SetNeural{id, n});
        }
        auto group = "PBR Material";
        bool changed = false;
        if (field({group, "pbr-albedo", "Albedo", values(m.baseColor.value_or(e.mesh ? e.mesh->base_color : glm::vec4(1))), 4, .005, 0, 1,
                   true})) {
            m.baseColor = rgba;
            changed = true;
        }
        if (field({group, "pbr-metallic", "Metallic", {m.metallic.value_or(e.mesh ? 1.f : 0.f)}, 1, .005, 0, 1})) {
            m.metallic = xyz.x;
            changed = true;
        }
        if (field({group, "pbr-roughness", "Roughness", {m.roughness.value_or(e.mesh ? 1.f : .5f)}, 1, .005, 0, 1})) {
            m.roughness = xyz.x;
            changed = true;
        }
        if (field({group, "pbr-emissive", "Emissive", values(m.emissive.value_or(glm::vec3(0))), 3, .005, 0, 1, true,
                   true})) {
            m.emissive = xyz;
            changed = true;
        }
        if (e.mesh && field({"PBR Material", "mesh-color", "Base color", values(e.mesh->base_color), 4, .005, 0, 1, true}))
            bus.preview(source, SetMesh{id, MeshEdit{{}, rgba, {}}});
        if (changed && e.neural) {
            e.neural->material = m;
            bus.preview(source, SetNeural{id, e.neural});
        } else if (changed)
            bus.preview(source, SetMesh{id, MeshEdit{{}, {}, {}, m}});
    }
    if (e.light) {
        auto &l = *e.light;
        LightEdit edit{};
        if (field({"Light", "light-color", "Color", values(l.color), 3, .005, 0, 1, true}))
            edit.color = xyz;
        if (field({"Light", "light-intensity", "HDR intensity", {l.intensity}, 1, .05, 0, 10000}))
            edit.intensity = xyz.x;
        if (l.type == LightComponent::Point && field({"Light", "light-range", "Range", {l.range}, 1, .05, .001}))
            edit.range = xyz.x;
        if (l.type == LightComponent::Directional &&
            field({"Light", "light-bias", "Shadow bias", {l.shadowBias}, 1, .0001, 0, 1}))
            edit.shadowBias = xyz.x;
        if (l.type == LightComponent::Directional &&
            field({"Light", "light-normal", "Normal bias", {l.normalBias}, 1, .001, 0, 1}))
            edit.normalBias = xyz.x;
        if (edit.color || edit.intensity || edit.range || edit.shadowBias || edit.normalBias)
            bus.preview(source, SetLight{id, edit});
    }
    if (e.sprite2D) {
        auto s = *e.sprite2D;
        if (field({"Sprite", "sprite-size", "Size", values(s.size), 2, .01, .001}))
            s.size = glm::vec2(xyz);
        if (field({"Sprite", "sprite-color", "Tint", values(s.color), 4, .005, 0, 1, true}))
            s.color = rgba;
        if (field({"Sprite", "sprite-uv", "UV", values(s.uv), 4}))
            s.uv = rgba;
        if (field({"Sprite", "sprite-end", "End", values(s.end), 2}))
            s.end = glm::vec2(xyz);
        if (field({"Sprite", "sprite-radius", "Radius", {s.radius}, 1, .01, 0}))
            s.radius = xyz.x;
        if (field({"Sprite", "sprite-thickness", "Thickness", {s.thickness}, 1, .01, 0}))
            s.thickness = xyz.x;
        if (field({"Sprite", "sprite-layer", "Layer", {double(s.layer)}, 1, 1}))
            s.layer = int(v[0]);
        if (field({"Sprite", "sprite-order", "Z order", {double(s.zOrder)}, 1, 1}))
            s.zOrder = int(v[0]);
        if (s != *e.sprite2D)
            bus.preview(source, SetSprite2D{id, s});
    }
}
} // namespace

std::vector<Field> RmlEditor::bindings(const Edit *change) {
    std::vector<Field> fields;
    entityFields(fields, scene_, change);
    auto &experiment = runtime_.experiment();
    auto &camera = experiment.camera;
    auto before = camera.state();
    fields.push_back({"Camera", "camera-position", "Position", values(before.position), 3, .05});
    fields.push_back({"Camera", "camera-target", "Target", values(before.target), 3, .05});
    fields.push_back({"Camera", "camera-fov", "FOV", {before.fovDegrees}, 1, .25, 1, 175});
    fields.push_back({"Camera", "camera-near", "Near", {before.nearPlane}, 1, .001, .001});
    fields.push_back({"Camera", "camera-far", "Far", {before.farPlane}, 1, 1, .01});
    fields.push_back({"Camera", "camera-mode", "Free mode", {double(before.mode == CameraMode::free)}, 1, 1, 0, 1});
    if (std::ranges::any_of(experiment.graph().passes, [](const auto &pass) { return pass.type == "render_2d"; })) {
        auto view = experiment.view2D;
        fields.push_back({"Camera", "view-position", "2D position", values(view.pos), 2});
        fields.push_back({"Camera", "view-zoom", "2D zoom", {view.zoom}, 1, .01, .001});
        if (change && change->id.starts_with("view-")) {
            if (change->id == "view-position")
                view.pos = {float(change->value[0]), float(change->value[1])};
            if (change->id == "view-zoom")
                view.zoom = float(change->value[0]);
            session(scene_.history(), change->id, experiment.view2D, view,
                    [runtime = &runtime_](auto value) { runtime->experiment().view2D = value; });
        }
    }
    if (scene_.document && scene_.selected.empty() && experiment.graph().resources.contains("environment_cube")) {
        auto render = scene_.document->renderSettings;
        auto slider = [&](std::string key, std::string label, float &value, double high) {
            fields.push_back({"Environment", key, label, {value}, 1, .005, 0, high});
            if (change && change->id == key) {
                value = float(change->value[0]);
                scene_.history().preview(source, render);
            }
        };
        slider("env-strength", "Environment", render.environmentIntensity, 16);
        slider("exposure", "Exposure", render.exposure, 16);
        slider("bloom-power", "Bloom intensity", render.bloomIntensity, 4);
        slider("bloom-start", "Threshold", render.bloomThreshold, 16);
        slider("bloom-knee", "Knee", render.bloomKnee, 1);
    }
    if (change && (change->op == Op::reset || change->id.starts_with("camera-"))) {
        auto next = before;
        auto v = change->value;
        if (change->op == Op::reset) {
            auto copy = camera;
            copy.reset();
            next = copy.state();
        }
        if (change->id == "camera-position")
            next.position = glm::vec3(v[0], v[1], v[2]);
        if (change->id == "camera-target")
            next.target = glm::vec3(v[0], v[1], v[2]);
        if (change->id == "camera-mode")
            next.mode = v[0] >= .5 ? CameraMode::free : CameraMode::orbit;
        if (change->id == "camera-near")
            next.nearPlane = float(v[0]);
        if (change->id == "camera-far")
            next.farPlane = float(v[0]);
        if (change->id == "camera-fov")
            next.fovDegrees = float(v[0]);
        session(scene_.history(), change->id, before, next,
                [runtime = &runtime_](auto config) { runtime->experiment().camera.update(config); });
    }
    for (auto &pass : experiment.passes)
        for (const auto &member : pass->layout.members) {
            if (!member.size || member.size > 16)
                continue;
            auto old = pass->value(member);
            Field f{"Parameters", "param-" + pass->name + "-" + member.name, member.name};
            if (auto vector = std::get_if<std::vector<double>>(&old)) {
                f.count = int(vector->size());
                std::ranges::copy(*vector, f.value.begin());
            } else if (auto scalar = std::get_if<double>(&old)) {
                f.value[0] = *scalar;
                if (experiment.neural() && member.name == "learning_rate") {
                    f.step = .0001;
                    f.low = 0;
                    f.high = .1;
                }
                if (experiment.neural() && member.name == "lambda_eikonal") {
                    f.step = .001;
                    f.low = 0;
                    f.high = 1;
                }
                if (experiment.neural() && member.name == "eikonal_eps") {
                    f.step = 1.0 / 4096;
                    f.low = 1.0 / 1024;
                    f.high = 1.0 / 32;
                }
                if (experiment.neural() && member.name == "spacing") {
                    f.step = .001;
                    f.low = .02;
                    f.high = 1;
                }
            } else if (auto integer = std::get_if<std::int64_t>(&old)) {
                f.value[0] = double(*integer);
                f.step = 1;
                if (experiment.neural() && member.name == "view_mode")
                    f.high = 1;
                if (member.kind == ParamKind::unsignedInteger)
                    f.low = 0;
            } else if (auto flag = std::get_if<bool>(&old)) {
                f.value[0] = *flag;
                f.step = 1;
                f.low = 0;
                f.high = 1;
            } else
                continue;
            fields.push_back(f);
            if (!change || change->id != f.id)
                continue;
            const auto &v = change->value;
            ParamValue next = v[0];
            if (f.count > 1)
                next = std::vector<double>(v.begin(), v.begin() + f.count);
            if (std::holds_alternative<bool>(old))
                next = v[0] >= .5;
            if (std::holds_alternative<std::int64_t>(old))
                next = std::int64_t(std::round(v[0]));
            session(scene_.history(), f.id, old, next,
                    [runtime = &runtime_, name = pass->name, member](const ParamValue &value) {
                        auto &active = runtime->experiment();
                        for (auto &p : active.passes)
                            if (p->name == name)
                                for (auto &m : p->layout.members)
                                    if (m.name == member.name && m.kind == member.kind && m.size == member.size &&
                                        p->set(m, value)) {
                                        active.invalidate();
                                        return;
                                    }
                    });
        }
    return fields;
}
} // namespace vsb
