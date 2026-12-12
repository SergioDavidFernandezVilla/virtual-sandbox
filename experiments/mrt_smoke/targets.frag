#version 450
layout(location = 0) out vec4 hdr_color;
layout(location = 1) out vec4 ldr_color;

void main() {
    hdr_color = vec4(2.0, 0.0, 0.0, 1.0);
    ldr_color = vec4(0.0, 0.75, 0.5, 1.0);
}
