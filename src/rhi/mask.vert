#version 450
layout(location=0) in vec3 position;
layout(push_constant) uniform Object { mat4 vp; mat4 world; };
void main() {
    gl_Position = vp * (world * vec4(position,1));
    gl_Position.z *= 1.00001;
}
