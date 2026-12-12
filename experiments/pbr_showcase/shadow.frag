#version 450
#include "scene.glsl"
#include "material.glsl"
layout(location = 0) in vec2 uv;
layout(location = 1) flat in uint objectIndex;
layout(location = 2) in vec4 tint;
layout(location = 3) flat in uint mirrored;
void main() {
    bool front = gl_FrontFacing != (mirrored != 0u);
    if (gltf.state.z == 0.0 && !front) discard;
    if (gltf.state.x == 1.0 && baseColor(pbr.materials[objectIndex], uv, tint).a < gltf.state.y) discard;
}
