#version 450

layout(set = 0, binding = 0) uniform sampler2D viewportImage;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;

void main() {
    vec4 source = texture(viewportImage, uv);
    vec3 x = max(source.rgb, vec3(0.0));
    color = vec4(x / (1.0 + x), 1.0);
}
