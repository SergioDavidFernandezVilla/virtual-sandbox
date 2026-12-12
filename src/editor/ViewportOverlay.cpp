#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "scene/ViewportMath.hpp"
#include "sandbox/Experiment.hpp"
#include <cmath>
#include <format>
#include "editor/EditorTheme.hpp"

namespace vsb {
namespace {
void ground(ImDrawList& draw, const Camera& camera, ImGuiViewportRect r) {
    const auto vp = camera.proj(r.width/r.height)*camera.view();
    const auto eye = camera.state().position;
    const float step = std::exp2(std::floor(std::log2(std::max(.25f,std::abs(eye.y)*.3f))));
    const auto center = glm::round(glm::vec2(eye.x,eye.z)/step);
    const auto screen = [&](glm::vec4 p) {
        return ImVec2{r.x+r.width*(.5f+.5f*p.x/p.w), r.y+r.height*(.5f+.5f*p.y/p.w)};
    };
    for (int axis=0;axis<2;++axis) {
        for (int i=-24;i<=24;++i) {
            const float fixed = center[axis]+float(i);
            const auto project = [&](int j) {
                glm::vec2 p;
                p[axis] = fixed;
                p[1-axis] = center[1-axis]+float(j);
                return vp*glm::vec4(p.x*step,0,p.y*step,1);
            };
            for (int j=-24;j<24;j+=2) {
                const float fade = 1.f-std::sqrt(float(i*i+(j+1)*(j+1)))/24.f;
                if (fade <= 0) continue;
                auto a = project(j), b = project(j+2);
                if (!clipGrid(a,b)) continue;
                const auto color = fixed==0 ? (axis ? 0xb84c52 : 0x427bc4) : 0x576679;
                const float alpha = fixed==0 ? .7f : std::fmod(fixed,5.f)==0 ? .38f : .21f;
                draw.AddLine(screen(a),screen(b),ImGui::GetColorU32(editorTheme::rgb(color,fade*alpha)));
            }
        }
    }
}

bool orientation(ImDrawList& draw,Camera& camera,ImGuiViewportRect r,bool interactive) {
    const float u = editorTheme::units(1);
    if (std::min(r.width,r.height)<110*u) return false;
    const ImVec2 c{r.x+r.width-54*u,r.y+54*u};
    const auto mouse = ImGui::GetIO().MousePos;
    const auto distance = [&](ImVec2 p) { return std::hypot(p.x-mouse.x,p.y-mouse.y); };
    const bool hover = interactive && distance(c)<=46*u;
    draw.AddCircleFilled(c,46*u,IM_COL32(14,18,25,hover ? 220 : 162),48);
    const auto view = camera.view();
    struct Tip { int axis; float sign, depth; ImVec2 pos; };
    std::array<Tip,6> tips{};
    for (int i=0;i<6;++i) {
        const int axis = i%3;
        const float sign = i<3 ? 1.f : -1.f;
        tips[i] = {axis,sign,sign*view[axis].z,
            {c.x+32*u*sign*view[axis].x,c.y-32*u*sign*view[axis].y}};
    }
    std::ranges::sort(tips,{},&Tip::depth);
    constexpr ImU32 colors[]{IM_COL32(241,121,129,255),IM_COL32(119,213,154,255),IM_COL32(123,182,250,255)};
    const Tip* hit = nullptr;
    for (const auto& tip : tips) {
        draw.AddLine(c,tip.pos,colors[tip.axis],1.5f*u);
        if (hover && distance(tip.pos)<11*u) hit=&tip;
    }
    editorTheme::Typeface bold(editorTheme::Font::strong);
    for (const auto& tip : tips) {
        const float radius = (tip.sign>0 ? 10.f : 5.f)*u;
        draw.AddCircleFilled(tip.pos,radius+u,IM_COL32(15,19,24,255));
        draw.AddCircleFilled(tip.pos,radius,hit==&tip ? IM_COL32_WHITE : colors[tip.axis]);
        if (tip.sign>0) {
            const char label[]{char('X'+tip.axis),0};
            const auto size = ImGui::CalcTextSize(label);
            draw.AddText({tip.pos.x-size.x*.5f,tip.pos.y-size.y*.5f},IM_COL32(18,23,30,255),label);
        }
    }
    if (hit) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsMouseClicked(0)) camera.update(alignedCamera(camera.state(),hit->axis,hit->sign));
    }
    return hover;
}
}

bool ViewportPanel::overlay(Experiment& experiment, SceneEditor& editor, ImGuiViewportRect r, bool interactive) {
    bool consumed = false;
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({r.x,r.y}, {r.x+r.width,r.y+r.height}, true);
    const auto accent = ImGui::GetColorU32(ImGuiCol_CheckMark);
    const auto faint = ImGui::GetColorU32(ImGuiCol_Text, .14f);
    if (editor.view2D) {
        const auto& camera = experiment.view2D;
        const auto extent = experiment.draw.extent;
        const glm::vec2 scale{camera.zoom*r.width/extent.width, -camera.zoom*r.height/extent.height};
        const auto screen = [&](glm::vec2 p) {
            const auto offset = (p - camera.pos) * scale;
            return ImVec2{r.x+r.width*.5f+offset.x, r.y+r.height*.5f+offset.y};
        };
        const auto origin = screen({0,0});
        const float step = std::exp2(std::ceil(std::log2(32.f/scale.x))) * scale.x;
        for (float x = r.x + std::fmod(origin.x-r.x, step); x < r.x+r.width; x += step)
            draw->AddLine({x,r.y},{x,r.y+r.height}, faint);
        for (float y = r.y + std::fmod(origin.y-r.y, step); y < r.y+r.height; y += step)
            draw->AddLine({r.x,y},{r.x+r.width,y}, faint);
        if (editor.document && editor.document->scene.contains(editor.selected)) {
            auto& scene = editor.document->scene;
            scene.update_world_transforms();
            if (const auto sprite = scene.entity(editor.selected).sprite2D) {
                const auto b = spriteBounds(*sprite, scene.world(editor.selected).world_matrix);
                const auto x = b.x * b.size.x * .5f, y = b.y * b.size.y * .5f;
                draw->AddQuad(screen(b.center-x-y),screen(b.center+x-y),screen(b.center+x+y),screen(b.center-x+y),accent,2);
            }
        }
    } else {
        const auto view = experiment.camera.view();
        if (editor.document && editor.document->scene.contains(editor.selected)) {
            auto& scene = editor.document->scene;
            scene.update_world_transforms();
            const auto extent = experiment.draw.extent;
            const auto clip = experiment.camera.proj(float(extent.width) / extent.height) *
                view * scene.world(editor.selected).world_matrix[3];
            if (clip.w > .001f) {
                const ImVec2 point{r.x + r.width * (.5f + .5f * clip.x / clip.w),
                                   r.y + r.height * (.5f + .5f * clip.y / clip.w)};
                draw->AddCircle(point, 6.f, accent, 0, 2.f);
            }
        }
        if (overlays_.showGrid(editor.view2D)) ground(*draw,experiment.camera,r);
        consumed = orientation(*draw,experiment.camera,r,interactive);
        if (overlays_.showHud(editor.view2D)) {
            editorTheme::Typeface mono(editorTheme::Font::mono);
            const auto size = experiment.draw.extent;
            const auto label = std::format("{:.0f} FPS  {:.2f} ms GPU  {}x{}",ImGui::GetIO().Framerate,
                                           experiment.profiler.last().total,size.width,size.height);
            const auto t = ImGui::CalcTextSize(label.c_str());
            if (t.x+32<r.width && r.height>t.y+40) {
                const ImVec2 p{r.x+10,r.y+r.height-t.y-18};
                draw->AddRectFilled(p,{p.x+t.x+14,p.y+t.y+8},IM_COL32(12,16,22,170),4);
                draw->AddText({p.x+7,p.y+4},IM_COL32(237,242,248,235),label.c_str());
            }
        }
    }
    draw->PopClipRect();
    return consumed;
}
}
