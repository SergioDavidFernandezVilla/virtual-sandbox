struct MaterialFactors {
    vec4 base;
    vec4 emissive;
    vec4 metallicRoughness;
};

layout(std430, set = 0, binding = 3) readonly buffer ScenePbr {
    mat4 lightSpace;
    vec4 shadow;
    vec4 sun;
    vec4 post;
    MaterialFactors materials[];
} pbr;
