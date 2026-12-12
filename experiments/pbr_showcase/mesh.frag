#version 450
#include "camera.glsl"
#include "scene.glsl"
#include "material.glsl"
layout(location = 0) in vec3 worldPosition;
layout(location = 1) in vec3 worldNormal;
layout(location = 2) in vec4 baseFactorsUv;
layout(location = 3) in vec4 normalOcclusionUv;
layout(location = 4) in vec2 emissiveUv;
layout(location = 5) in vec4 tangent;
layout(location = 6) in vec4 tint;
layout(location = 7) flat in uvec3 indices;
layout(location = 0) out vec4 hdr;

struct Light {
    vec4 position_type;
    vec4 color_intensity;
    vec4 range;
};
layout(std140, set = 0, binding = 2) uniform SceneLights { Light lights[8]; };
layout(set = 0, binding = 4) uniform sampler2D shadow_map;
layout(set = 0, binding = 6) uniform samplerCube environment_diffuse;
layout(set = 0, binding = 7) uniform samplerCube environment_specular;
layout(set = 0, binding = 8) uniform sampler2D environment_brdf;

const float pi = 3.14159265359;
vec3 fresnel(float cosine, vec3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - cosine, 5.0);
}

float distribution(float nh, float roughness) {
    float a2 = pow(roughness, 4.0);
    float denom = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / max(pi * denom * denom, 1e-7);
}

float visibility(float nv, float nl, float roughness) {
    float a2 = pow(roughness, 4.0);
    float lv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float ll = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(lv + ll, 1e-5);
}

float shadowVisibility(vec3 normal) {
    vec4 clip = pbr.lightSpace * vec4(worldPosition + normal * pbr.shadow.y, 1);
    vec2 coord = clip.xy * 0.5 + 0.5;
    if (any(lessThan(coord, vec2(0))) || any(greaterThanEqual(coord, vec2(1))) ||
        clip.z <= 0.0 || clip.z >= 1.0)
        return 1.0;
    ivec2 size = textureSize(shadow_map, 0);
    ivec2 center = ivec2(coord * vec2(size));
    float result = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            ivec2 index = center + ivec2(x, y);
            if (any(lessThan(index, ivec2(0))) || any(greaterThanEqual(index, size))) {
                result += 1.0;
                continue;
            }
            float depth = texture(shadow_map, (vec2(index) + 0.5) / vec2(size)).r;
            result += float(clip.z + pbr.shadow.x >= depth);
        }
    return result / 9.0;
}

vec3 mappedNormal(vec3 n) {
    if (gltf.state.w == 0.0)
        return n;
    vec3 t = tangent.xyz;
    float handedness = tangent.w;
    if (abs(handedness) < 0.5) {
        vec3 x = dFdx(worldPosition), y = dFdy(worldPosition);
        vec2 du = dFdx(normalOcclusionUv.xy), dv = dFdy(normalOcclusionUv.xy);
        float determinant = du.x * dv.y - du.y * dv.x;
        if (abs(determinant) < 1e-12)
            return n;
        handedness = sign(determinant);
        t = (x * dv.y - y * du.y) * handedness;
        vec3 b = (y * du.x - x * dv.x) * handedness;
        handedness = dot(cross(n, t), b) < 0.0 ? -1.0 : 1.0;
    }
    t -= n * dot(t, n);
    float tangentLength = dot(t, t);
    if (!(tangentLength > 1e-18) || isinf(tangentLength))
        return n;
    t *= inversesqrt(tangentLength);
    vec3 sampleValue = texture(normalMap, normalOcclusionUv.xy).rgb * 2.0 - 1.0;
    sampleValue.xy *= gltf.factors.z;
    vec3 mapped = mat3(t, cross(n, t) * handedness, n) * sampleValue;
    float lengthSquared = dot(mapped, mapped);
    return lengthSquared > 1e-12 && !isinf(lengthSquared) ? mapped * inversesqrt(lengthSquared) : n;
}

void main() {
    MaterialFactors material = pbr.materials[indices.x];
    vec4 color = baseColor(material, baseFactorsUv.xy, tint);
    vec2 packed = texture(metallicRoughnessMap, baseFactorsUv.zw).bg;
    float metallic = (material.metallicRoughness.x >= 0.0 ? material.metallicRoughness.x : gltf.factors.x) * packed.x;
    float roughness = max(0.05, (material.metallicRoughness.y >= 0.0 ?
        material.metallicRoughness.y : gltf.factors.y) * packed.y);
    float ao = mix(1.0, texture(occlusionMap, normalOcclusionUv.zw).r, gltf.factors.w);
    vec3 emissive = (material.emissive.x >= 0.0 ? material.emissive.rgb : gltf.emissive.rgb) *
        texture(emissiveMap, emissiveUv).rgb;
    bool front = gl_FrontFacing != (indices.z != 0u);
    vec3 n = mappedNormal(normalize(worldNormal) * (front ? 1.0 : -1.0));
    if (gltf.state.z == 0.0 && !front) discard;
    if (gltf.state.x == 1.0 && color.a < gltf.state.y) discard;
    vec3 base = color.rgb;
    vec3 v = normalize(camera.position_fov.xyz - worldPosition);
    float nv = max(dot(n, v), 1e-4);
    vec3 f0 = mix(vec3(0.04), base, metallic);
    vec3 lighting = vec3(0);
    for (uint i = 0; i < min(indices.y, 8u); ++i) {
        Light light = lights[i];
        bool point = light.position_type.w > 0.5;
        vec3 offset = point ? light.position_type.xyz - worldPosition : -light.position_type.xyz;
        float distanceToLight = max(length(offset), 1e-4);
        vec3 l = offset / distanceToLight;
        float nl = max(dot(n, l), 0.0);
        if (nl <= 0.0) continue;
        vec3 halfway = v + l;
        vec3 h = halfway * inversesqrt(max(dot(halfway, halfway), 1e-8));
        vec3 f = fresnel(clamp(dot(v, h), 0.0, 1.0), f0);
        vec3 specular = f * distribution(max(dot(n, h), 0.0), roughness) * visibility(nv, nl, roughness);
        vec3 diffuse = (1.0 - f) * (1.0 - metallic) * base / pi;
        float fade = point ? max(1.0 - pow(distanceToLight / light.range.x, 4.0), 0.0) : 1.0;
        float power = point ? fade * fade / max(distanceToLight * distanceToLight, 0.01) : 1.0;
        float shadow = int(i) == int(pbr.shadow.z) ? shadowVisibility(n) : 1.0;
        lighting += (diffuse + specular) * light.color_intensity.rgb * light.color_intensity.w * nl * power * shadow;
    }
    vec3 f = f0 + (max(vec3(1.0 - roughness), f0) - f0) * pow(1.0 - nv, 5.0);
    vec3 diffuse = texture(environment_diffuse, n).rgb * base * (1.0 - f) * (1.0 - metallic);
    float lastMip = float(textureQueryLevels(environment_specular) - 1);
    vec3 spec = textureLod(environment_specular, reflect(-v, n), roughness * lastMip).rgb;
    vec2 brdf = texture(environment_brdf, vec2(nv, roughness)).rg;
    float alpha = gltf.state.x == 2.0 ? color.a : 1.0;
    hdr = vec4((lighting + (diffuse + spec * (f0 * brdf.x + brdf.y)) * pbr.sun.w * ao + emissive) * alpha, alpha);
}
