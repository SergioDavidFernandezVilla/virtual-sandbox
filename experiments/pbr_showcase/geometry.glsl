layout(push_constant) uniform Globals {
    uvec2 resolution;
    float time;
    float delta_time;
    uint frame;
    uint object_index;
    uint primitive_index;
    uint flags;
} globals;

struct SceneObject {
    mat4 model;
    mat4 inv_model;
    vec4 tint;
    uvec4 meta;
};
layout(std430, set = 0, binding = 1) readonly buffer SceneObjects {
    SceneObject objects[];
};
