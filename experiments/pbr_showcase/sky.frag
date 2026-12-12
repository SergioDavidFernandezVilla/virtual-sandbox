#version 450
#include "camera.glsl"
#include "scene.glsl"
layout(location = 0) in vec2 ndc;
layout(location = 0) out vec4 hdr;
layout(set = 0, binding = 5) uniform samplerCube environment_cube;
void main() {
    vec4 point = camera.inv_view_proj * vec4(ndc, 0.0, 1.0);
    vec3 direction = normalize(point.xyz - camera.position_fov.xyz * point.w);
    hdr = vec4(texture(environment_cube, direction).rgb * pbr.sun.w, 1.0);
}
