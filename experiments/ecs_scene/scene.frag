#version 460
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vPosition;
layout(location = 2) flat in vec4 vColor;
layout(location = 3) flat in uint vLightCount;
layout(location = 0) out vec4 outColor;

struct Light {
    vec4 position_type;
    vec4 color_intensity;
    vec4 range;
};
layout(std140, set = 0, binding = 2) uniform SceneLights {
    Light lights[8];
};

void main() {
    vec3 normal = normalize(vNormal);
    vec3 irradiance = vec3(0.16);
    for (uint i = 0; i < min(vLightCount, 8u); ++i) {
        Light light = lights[i];
        bool point = light.position_type.w == 1;
        vec3 offset = point ? light.position_type.xyz - vPosition : -light.position_type.xyz;
        float distanceToLight = max(length(offset), 1e-5);
        float attenuation = point ? max(0, 1 - distanceToLight / light.range.x) : 1;
        irradiance += light.color_intensity.rgb * light.color_intensity.w *
            max(dot(normal, offset / distanceToLight), 0) * attenuation * attenuation;
    }
    vec3 lit = vColor.rgb * irradiance;
    outColor = vec4(pow(lit / (1 + lit), vec3(1.0 / 2.2)), vColor.a);
}
