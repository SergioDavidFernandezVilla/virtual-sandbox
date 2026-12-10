#version 460
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vPosition;
layout(location = 2) flat out vec4 vColor;
layout(location = 3) flat out uint vLightCount;

layout(push_constant) uniform Globals {
    uvec2 resolution;
    float time;
    float delta_time;
    uint frame;
    uint object_index;
    uint _pad1;
    uint _pad2;
} globals;

layout(std140, set = 0, binding = 0) uniform Camera {
    mat4 view;
    mat4 proj;
    mat4 view_proj;
    mat4 inv_view_proj;
    vec4 position_fov;
    vec4 forward_near;
} camera;

struct SceneObject {
    mat4 model;
    mat4 inv_model;
    vec4 base_color;
    uvec4 meta;
};
layout(std430, set = 0, binding = 1) readonly buffer SceneObjects {
    SceneObject objects[];
};

void main() {
    SceneObject object = objects[globals.object_index];
    vec4 world = object.model * vec4(position, 1);
    gl_Position = camera.view_proj * world;
    vNormal = transpose(mat3(object.inv_model)) * normal;
    vPosition = world.xyz;
    vColor = object.base_color;
    vLightCount = object.meta.y;
}
