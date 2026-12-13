#version 450
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec2 texcoord;
layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 tint;
layout(push_constant) uniform Draw {
    vec2 scale;
    vec2 translation;
    uint mode;
    uint srgb;
} draw;
void main() {
    gl_Position = vec4((position + draw.translation) * draw.scale - 1.0, 0.0, 1.0);
    uv = texcoord;
    tint = color;
}
