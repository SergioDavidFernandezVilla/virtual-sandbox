layout(set = 1, binding = 0) uniform sampler2D baseColorMap;
layout(set = 1, binding = 1) uniform sampler2D metallicRoughnessMap;
layout(set = 1, binding = 2) uniform sampler2D normalMap;
layout(set = 1, binding = 3) uniform sampler2D occlusionMap;
layout(set = 1, binding = 4) uniform sampler2D emissiveMap;
layout(std140, set = 1, binding = 5) uniform GltfMaterial {
    vec4 base;
    vec4 emissive;
    vec4 factors;
    vec4 state;
} gltf;

vec4 baseColor(MaterialFactors overrides, vec2 uv, vec4 tint) {
    vec4 factor = overrides.base.x >= 0.0 ? overrides.base : gltf.base;
    return factor * texture(baseColorMap, uv) * tint;
}
