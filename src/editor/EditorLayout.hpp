#pragma once
#include "core/Camera.hpp"
#include <algorithm>
#include <filesystem>
#include <vector>

namespace vsb {
struct AssetView {
    bool grid = true;
    float card = 96;
    int columns(float width, float scale) const {
        return grid ? std::max(1,int(width / ((card+6)*scale))) : 1;
    }
};

inline std::vector<std::filesystem::path> crumbs(const std::filesystem::path& scope,
                                                std::filesystem::path folder) {
    std::vector<std::filesystem::path> result;
    if (folder.has_root_path()) return result;
    while (folder != scope) {
        if (folder.empty() || folder.filename()==".." || folder.filename()==".") return {};
        result.push_back(folder);
        folder = folder.parent_path();
    }
    std::reverse(result.begin(),result.end());
    return result;
}

struct OverlayOptions {
    bool grid = true, hud = true;
    bool showGrid(bool twoD) const { return grid && !twoD; }
    bool showHud(bool twoD) const { return hud && !twoD; }
};

inline CameraConfig alignedCamera(CameraConfig camera, int axis, float sign) {
    const float distance = glm::distance(camera.position,camera.target);
    camera.position = camera.target;
    camera.position[axis] += sign * distance;
    return camera;
}

// Clip in homogeneous coordinates before division. Reverse-Z near is z=w.
inline bool clipGrid(glm::vec4& a, glm::vec4& b) {
    const auto plane = [&](float x,float y) {
        if (x < 0 && y < 0) return false;
        if (x < 0) a = glm::mix(a,b,x/(x-y));
        else if (y < 0) b = glm::mix(b,a,y/(y-x));
        return true;
    };
    return plane(a.w-a.z,b.w-b.z) && plane(a.z,b.z) &&
        plane(a.w+a.x,b.w+b.x) && plane(a.w-a.x,b.w-b.x) &&
        plane(a.w+a.y,b.w+b.y) && plane(a.w-a.y,b.w-b.y) && a.w>0 && b.w>0;
}
}
