#version 450
layout(location=0) in vec4 rgba;
layout(location=0) out vec4 color;
void main() { color = vec4(rgba.rgb*rgba.a,rgba.a); }
