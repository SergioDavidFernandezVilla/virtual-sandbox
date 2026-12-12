#pragma once
#include <imgui.h>
namespace vsb {
enum class Icon { play,pause,step,stop,select,move,rotate,scale,world,local,snap,undo,redo,
                  mesh,light,sprite,camera,node,folder,eye,hidden };
void drawIcon(Icon icon, ImVec2 center, ImU32 color);
bool iconButton(Icon icon, const char* tooltip, bool active=false);
}
