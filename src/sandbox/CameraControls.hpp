#pragma once
#include "core/Camera.hpp"

namespace vsb {
void cameraControls(Camera& camera, float delta, bool shortcuts, bool hover, bool left, bool middle, bool right, bool resetShortcut = true);
}
