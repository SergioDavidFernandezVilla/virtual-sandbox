#include "editor/ViewportPanel.hpp"
#include "editor/SceneEditor.hpp"
#include "scene/ViewportMath.hpp"
#include "sandbox/Experiment.hpp"
#include <cmath>

namespace vsb {
void ViewportPanel::overlay(Experiment& experiment, SceneEditor& editor, ImGuiViewportRect r) {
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
        const ImVec2 center{r.x+40, r.y+r.height-40};
        for (int i = 0; i < 3; ++i) {
            const ImVec2 end{center.x+26*view[i].x,center.y-26*view[i].y};
            draw->AddLine(center,end,accent,2);
            constexpr char axes[] = "XYZ";
            draw->AddText(end,accent,axes+i,axes+i+1);
        }
    }
    draw->PopClipRect();
}
}
