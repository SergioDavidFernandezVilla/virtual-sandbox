#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texcoord;
layout(location = 2) in vec4 color;
layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 tint;
layout(push_constant) uniform Transform {
    vec2 scale;
    vec2 translation;
} view;

void main() {
    gl_Position = vec4(position * view.scale + view.translation, 0, 1);
    uv = texcoord;
    tint = color;
}
