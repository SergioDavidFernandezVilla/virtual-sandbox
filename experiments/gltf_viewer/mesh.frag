#version 450
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec4 color;

layout(std140, set = 0, binding = 0) uniform Camera {
    mat4 view;
    mat4 proj;
    mat4 view_proj;
    mat4 inv_view_proj;
    vec4 position_fov;
    vec4 forward_near;
} camera;

layout(std140, set = 0, binding = 1) uniform Params {
    vec3 light_dir;
    float roughness;
} controls;

void main() {
    vec3 n = normalize(worldNormal);
    vec3 l = normalize(controls.light_dir);
    vec3 v = normalize(camera.position_fov.xyz - worldPosition);
    vec3 h = normalize(l + v);
    vec2 grid = abs(fract(uv * 8.0 + 0.5) - 0.5) / max(fwidth(uv * 8.0), vec2(0.001));
    float line = 1.0 - smoothstep(0.42, 1.25, min(grid.x, grid.y));
    float edge = 1.0 - smoothstep(0.012, 0.028, min(min(uv.x, uv.y), min(1.0 - uv.x, 1.0 - uv.y)));
    vec3 base = mix(vec3(0.026, 0.25, 0.31), vec3(0.17, 0.64, 0.73), clamp(line * 0.55 + edge, 0.0, 1.0));
    float diffuse = max(dot(n, l), 0.0);
    float specular = pow(max(dot(n, h), 0.0), mix(96.0, 8.0, clamp(controls.roughness, 0.0, 1.0)));
    vec3 rgb = base * (0.30 + 0.92 * diffuse) + 0.32 * specular;
    color = vec4(pow(clamp(rgb, 0.0, 1.0), vec3(1.0 / 2.2)), 1.0);
}
