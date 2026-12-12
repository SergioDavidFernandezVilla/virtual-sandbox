#version 450
#include "camera.glsl"
#include "geometry.glsl"
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 4) in vec2 inBaseUv;
layout(location = 5) in vec2 inFactorsUv;
layout(location = 6) in vec2 inNormalUv;
layout(location = 7) in vec2 inOcclusionUv;
layout(location = 8) in vec2 inEmissiveUv;
layout(location = 9) in vec4 inTangent;
layout(location = 10) in vec4 vertexColor;
layout(location = 0) out vec3 worldPosition;
layout(location = 1) out vec3 worldNormal;
layout(location = 2) out vec4 baseFactorsUv;
layout(location = 3) out vec4 normalOcclusionUv;
layout(location = 4) out vec2 emissiveUv;
layout(location = 5) out vec4 tangent;
layout(location = 6) out vec4 tint;
layout(location = 7) flat out uvec3 indices;

void main() {
    SceneObject object = objects[globals.object_index];
    vec4 world = object.model * vec4(position, 1);
    gl_Position = camera.view_proj * world;
    worldPosition = world.xyz;
    worldNormal = transpose(mat3(object.inv_model)) * normal;
    baseFactorsUv = vec4(inBaseUv, inFactorsUv);
    normalOcclusionUv = vec4(inNormalUv, inOcclusionUv);
    emissiveUv = inEmissiveUv;
    tint = object.tint * vertexColor;
    tangent = vec4(mat3(object.model) * inTangent.xyz, object.meta.z == 0u ? inTangent.w : -inTangent.w);
    indices = uvec3(globals.object_index, object.meta.y, object.meta.z);
}
