#include "editor/EditorWidgets.hpp"
#include "editor/EditorTheme.hpp"
#include "editor/SceneEditor.hpp"
#include "sandbox/SandboxRuntime.hpp"
#include <cstring>

namespace vsb::widgets {
namespace {
Gesture control(bool changed) {
    outline();
    return {changed,ImGui::IsItemDeactivatedAfterEdit() || (changed && !ImGui::IsItemActive())};
}

template<class Value, class Apply>
void session(SceneEditor& editor, Gesture gesture, const std::string& name,
             Value before, Value after, Apply apply) {
    if (gesture.changed && before != after) {
        editor.edit([&](CommandBus& bus) {
            bus.previewSession(name,[=]{ apply(before); },[=]{ apply(after); });
        });
    }
    if (gesture.finish)
        editor.edit([](CommandBus& bus) { bus.finishPreview(PreviewSource::inspector); });
}

void cameraFields(SceneEditor& editor, Camera& camera) {
    Properties table("camera-fields");
    if (!table.open) return;
    const auto update = [runtime=editor.runtime](CameraConfig value) {
        runtime->experiment().camera.update(value);
    };
    auto config = camera.state();
    const auto vector = [&](const char* label,glm::vec3& value) {
        field(label);
        const auto result = axes(label,&value.x,.05f);
        session(editor,result,label,camera.state(),config,update);
    };
    vector("Position",config.position);
    vector("Target",config.target);
    field("FOV");
    {
        editorTheme::Typeface mono(editorTheme::Font::mono);
        const auto result = control(ImGui::SliderFloat("##fov",&config.fovDegrees,1,175,"%.1f deg",
                                                       ImGuiSliderFlags_AlwaysClamp));
        session(editor,result,"FOV",camera.state(),config,update);
    }
    field("Camera");
    if (ImGui::Button("Reset Camera")) {
        auto reset = camera;
        reset.reset();
        session(editor,{true,true},"Reset Camera",camera.state(),reset.state(),update);
    }
}

using Bytes = std::array<std::byte,16>;
template<class T,class Draw>
Gesture scalar(Bytes& bytes,Draw draw) {
    T value{};
    std::memcpy(&value,bytes.data(),sizeof value);
    const auto result = control(draw(value));
    if (result.changed) std::memcpy(bytes.data(),&value,sizeof value);
    return result;
}

Gesture parameter(const ParamMember& member,Bytes& bytes,bool neural) {
    if (member.kind==ParamKind::vec3) {
        std::array<float,3> value{};
        std::memcpy(value.data(),bytes.data(),sizeof value);
        const auto result = axes(member.name.c_str(),value.data(),.01f);
        if (result.changed) std::memcpy(bytes.data(),value.data(),sizeof value);
        return result;
    }
    editorTheme::Typeface mono(editorTheme::Font::mono);
    if (neural && member.kind == ParamKind::floating &&
        (member.name == "learning_rate" || member.name == "spacing")) {
        const bool rate = member.name == "learning_rate";
        return scalar<float>(bytes,[&](float& value) {
            return ImGui::DragFloat("##value",&value,rate ? .0001f : .001f,
                rate ? 0.f : .02f,rate ? .1f : 1.f,rate ? "%.4f" : "%.3f",ImGuiSliderFlags_AlwaysClamp);
        });
    }
    switch (member.kind) {
    case ParamKind::boolean:
        return scalar<std::uint32_t>(bytes,[](auto& v) {
            bool b = v!=0;
            const bool changed = ImGui::Checkbox("##value",&b);
            v = b;
            return changed;
        });
    case ParamKind::integer:
        return scalar<std::int32_t>(bytes,[](auto& v) { return ImGui::InputScalar("##value",ImGuiDataType_S32,&v); });
    case ParamKind::unsignedInteger:
        return scalar<std::uint32_t>(bytes,[](auto& v) { return ImGui::InputScalar("##value",ImGuiDataType_U32,&v); });
    default:
        return scalar<std::array<float,4>>(bytes,[&](auto& v) {
            return ImGui::DragScalarN("##value",ImGuiDataType_Float,v.data(),int(member.size/4),.01f);
        });
    }
}

void parameters(SceneEditor& editor, ExperimentPass& pass) {
    Properties table("reflected");
    if (!table.open) return;
    for (const auto& member : pass.layout.members) {
        Bytes before{};
        if (member.size>before.size()) continue;
        std::memcpy(before.data(),pass.paramData(member),member.size);
        auto after = before;
        ImGui::PushID(member.name.c_str());
        field(member.name.c_str());
        const auto result = parameter(member,after,editor.runtime->experiment().neural());
        ImGui::PopID();
        // Resize and reload can replace pass allocations. Resolve the binding on replay.
        session(editor,result,pass.name+" / "+member.name,before,after,
            [runtime=editor.runtime,name=pass.name,member](const Bytes& value) {
                auto& experiment = runtime->experiment();
                for (auto& candidate : experiment.passes) {
                    if (candidate->name!=name) continue;
                    for (const auto& m : candidate->layout.members) {
                        if (m.name!=member.name || m.kind!=member.kind || m.size!=member.size) continue;
                        std::memcpy(candidate->paramData(m),value.data(),m.size);
                        experiment.invalidate();
                        return;
                    }
                }
            });
    }
}
}

void experimentControls(SceneEditor& editor,Experiment& experiment,const char* selected) {
    if (card("Camera")) cameraFields(editor,experiment.camera);
    if (card("Parameters")) {
        bool reflected = false;
        for (auto& pass : experiment.passes) {
            if (pass->layout.members.empty()) continue;
            reflected = true;
            if (pass->name==selected) ImGui::SetNextItemOpen(true,ImGuiCond_Always);
            if (ImGui::TreeNode(pass->name.c_str())) {
                parameters(editor,*pass);
                ImGui::TreePop();
            }
        }
        if (!reflected) ImGui::TextDisabled("This experiment has no reflected parameters.");
    }
}
}
