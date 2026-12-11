#pragma once
#include "core/Camera.hpp"

namespace vsb {
void cameraControls(Camera& camera, float delta, bool keyboard, bool hover, bool orbit, bool pan, bool freeLook,
                    bool resetShortcut);
}
