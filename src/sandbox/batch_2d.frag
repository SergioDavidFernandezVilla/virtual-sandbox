#version 450

layout(set = 0, binding = 1) uniform sampler2D sourceTexture;
layout(location = 0) in vec2 localPosition;
layout(location = 1) in vec2 uv;
layout(location = 2) flat in vec4 tint;
layout(location = 3) flat in vec4 form;
layout(location = 4) flat in vec2 halfSize;
layout(location = 0) out vec4 outColor;

float boxDistance(vec2 p, vec2 halfBounds, float radius) {
    vec2 edge = abs(p) - halfBounds + radius;
    return length(max(edge, vec2(0))) + min(max(edge.x, edge.y), 0.0) - radius;
}

void main() {
    int kind = int(form.x);
    vec4 color = tint;
    float coverage = 1.0;
    if (kind == 0) {
        color *= texture(sourceTexture, uv);
    } else if (kind == 5) {
        float scalar = clamp(texture(sourceTexture, uv).r, 0.0, 1.0);
        color.rgb *= mix(vec3(0, 0, 1), vec3(1, 0.5, 0), scalar);
    } else {
        float radius = min(halfSize.x, halfSize.y);
        float distance;
        if (kind == 1) {
            distance = boxDistance(localPosition, halfSize, min(form.y, radius));
        } else if (kind == 2) {
            distance = length(localPosition) - radius;
        } else if (kind == 3) {
            float halfSegment = 0.5 * form.w;
            vec2 point = vec2(clamp(localPosition.x, -halfSegment, halfSegment), 0);
            distance = length(localPosition - point) - 0.5 * form.z;
        } else {
            float halfThickness = 0.5 * min(form.z, radius);
            distance = abs(length(localPosition) - (radius - halfThickness)) - halfThickness;
        }
        float pixel = max(fwidth(distance), 0.0001);
        coverage = 1.0 - smoothstep(-pixel * 0.5, pixel * 0.5, distance);
    }
    float alpha = color.a * coverage;
    outColor = vec4(color.rgb * alpha, alpha);
}
