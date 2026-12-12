#version 450

layout(set = 0, binding = 0) uniform sampler2D viewportImage;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;

void main() {
    vec4 source = texture(viewportImage, uv);
    color = vec4(vec3(clamp(0.5 + source.r, 0.0, 1.0)), 1.0);
}
