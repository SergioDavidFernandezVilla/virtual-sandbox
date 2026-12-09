#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in float u;
layout(location = 3) in float v;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec2 uv;

layout(std140, set = 0, binding = 0) uniform Camera {
    mat4 view;
    mat4 proj;
    mat4 view_proj;
    mat4 inv_view_proj;
    vec4 position_fov;
    vec4 forward_near;
} camera;

void main() {
    worldPosition = position;
    worldNormal = normal;
    uv = vec2(u, v);
    gl_Position = camera.view_proj * vec4(position, 1.0);
}
