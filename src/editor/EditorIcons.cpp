#include "editor/EditorIcons.hpp"
#include "editor/EditorTheme.hpp"
#include <cmath>
#include <algorithm>

namespace vsb {
void drawIcon(Icon icon, ImVec2 center, ImU32 color) {
    auto* d = ImGui::GetWindowDrawList();
    const float unit = ImGui::GetFontSize()/16;
    const float density = ImGui::GetIO().DisplayFramebufferScale.x;
    const float stroke = std::max(1.f,std::round(1.5f*unit*density))/density;
    const auto p = [&](float x,float y) {
        return ImVec2{std::round((center.x+x*unit)*density)/density,
                      std::round((center.y+y*unit)*density)/density};
    };
    const auto line = [&](float x,float y,float u,float v) { d->AddLine(p(x,y),p(u,v),color,stroke); };
    const auto rect = [&](float x,float y,float u,float v) { d->AddRect(p(x,y),p(u,v),color,unit,0,stroke); };
    const auto circle = [&](float radius) { d->AddCircle(center,radius*unit,color,24,stroke); };
    switch (icon) {
    case Icon::play: d->AddTriangleFilled(p(-4,-6),p(6,0),p(-4,6),color); break;
    case Icon::pause:
        d->AddRectFilled(p(-5,-6),p(-2,6),color); d->AddRectFilled(p(2,-6),p(5,6),color); break;
    case Icon::step: d->AddTriangleFilled(p(-6,-5),p(2,0),p(-6,5),color); line(5,-6,5,6); break;
    case Icon::stop: d->AddRectFilled(p(-5,-5),p(5,5),color,unit); break;
    case Icon::select: d->AddTriangleFilled(p(-5,-7),p(6,1),p(-3,5),color); line(0,1,4,7); break;
    case Icon::move:
        line(-7,0,7,0); line(0,-7,0,7);
        for (float a : {-1.f,1.f}) for (float b : {-1.f,1.f}) {
            line(a*7,0,a*4,b*3); line(0,a*7,b*3,a*4);
        }
        break;
    case Icon::rotate:
        d->PathArcTo(center,6*unit,-1.5f,3.9f,24); d->PathStroke(color,0,stroke);
        line(-5,-4,-5,1); line(-5,-4,0,-4); break;
    case Icon::scale: rect(-6,-1,1,6); line(-1,1,6,-6); line(6,-6,6,-1); line(6,-6,1,-6); break;
    case Icon::world: circle(7); line(-7,0,7,0); d->AddEllipse(center,{3*unit,7*unit},color,0,20,stroke); break;
    case Icon::local: line(-4,4,6,4); line(-4,4,-4,-6); line(-4,4,5,-5); break;
    case Icon::snap: rect(-6,-6,6,6); line(0,-6,0,6); line(-6,0,6,0); break;
    case Icon::undo: case Icon::redo: {
        const float a = icon==Icon::undo ? 1.f : -1.f;
        line(-6*a,-2,-2*a,-6); line(-6*a,-2,-2*a,2);
        d->AddBezierCubic(p(-6*a,-2),p(5*a,-3),p(6*a,-1),p(6*a,5),color,stroke);
        break;
    }
    case Icon::mesh:
        for (float a : {-6.f,6.f}) {
            line(0,-7,a,-4); line(a,-4,0,0); line(a,-4,a,4); line(a,4,0,7);
        }
        line(0,0,0,7); break;
    case Icon::light:
        circle(3);
        for (int i=0;i<8;++i) {
            const float x = std::cos(i*.7854f), y = std::sin(i*.7854f);
            line(5*x,5*y,8*x,8*y);
        }
        break;
    case Icon::sprite: rect(-6,-6,6,6); line(-6,3,-2,-1); line(-2,-1,3,5);
        d->AddCircleFilled(p(2,-2),1.5f*unit,color); break;
    case Icon::camera: rect(-7,-4,2,4); line(2,-1,7,-4); line(7,-4,7,4); line(7,4,2,1); break;
    case Icon::folder: rect(-7,-3,7,5); line(-6,-5,-1,-5); break;
    case Icon::eye:
    case Icon::hidden:
        d->AddEllipse(center,{7*unit,4*unit},color,0,24,stroke);
        circle(1.5f);
        if (icon==Icon::hidden) line(-6,-6,6,6);
        break;
    case Icon::node: circle(5); break;
    }
}

bool iconButton(Icon icon, const char* tooltip, bool active) {
    const float size = ImGui::GetFrameHeight()+editorTheme::units(3);
    const auto pos = ImGui::GetCursorScreenPos();
    const bool play = icon==Icon::play;
    ImGui::PushID(tooltip);
    ImGui::PushStyleColor(ImGuiCol_Button,play ? editorTheme::rgb(0x38634F) :
        active ? editorTheme::selection : editorTheme::elevated);
    const bool pressed = ImGui::Button("##tool",{size,0});
    ImGui::PopStyleColor();
    drawIcon(icon,{pos.x+size*.5f,pos.y+ImGui::GetFrameHeight()*.5f},ImGui::GetColorU32(ImGuiCol_Text));
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("%s",tooltip);
    ImGui::PopID();
    return pressed;
}
}
