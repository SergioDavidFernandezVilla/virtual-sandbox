#version 450

layout(set = 0, binding = 0) uniform sampler2D viewportImage;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;

void main() {
    vec4 source = texture(viewportImage, uv);
    color = source * vec4(tint.rgb * tint.a, tint.a);
}
