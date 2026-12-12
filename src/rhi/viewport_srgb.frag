#version 450
layout(set = 0, binding = 0) uniform sampler2D viewportImage;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;

void main() {
    vec4 source = texture(viewportImage, uv);
    vec3 encoded = source.rgb * tint.rgb * tint.a;
    vec3 linear = mix(encoded / 12.92, pow((encoded + 0.055) / 1.055, vec3(2.4)),
                      greaterThan(encoded, vec3(0.04045)));
    color = vec4(linear, source.a * tint.a);
}
