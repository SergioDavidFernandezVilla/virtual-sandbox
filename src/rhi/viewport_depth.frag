#version 450
layout(set = 0, binding = 0) uniform sampler2D viewportImage;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;

void main() {
    float reverseDepth = texture(viewportImage, uv).r;
    float distance = 1.0 - clamp(reverseDepth, 0.0, 1.0);
    color = vec4(vec3(distance), 1.0);
}
