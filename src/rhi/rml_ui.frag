#version 450
layout(set = 0, binding = 0) uniform sampler2D image;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 tint;
layout(location = 0) out vec4 color;
layout(push_constant) uniform Draw {
    vec2 scale;
    vec2 translation;
    uint mode;
    uint srgb;
} draw;
void main() {
    vec4 pixel = texture(image, uv);
    switch (draw.mode) {
    case 1: pixel.rgb *= pixel.a; break;
    case 3: {
        vec3 hdr = max(pixel.rgb, vec3(0.0));
        pixel = vec4(hdr / (1.0 + hdr), 1.0);
        break;
    }
    case 4: pixel.a = 1.0; break;
    case 5: pixel = vec4(vec3(clamp(pixel.r, 0.0, 1.0)), 1.0); break;
    case 6: pixel = vec4(vec3(1.0 - clamp(pixel.r, 0.0, 1.0)), 1.0); break;
    case 7: pixel = vec4(vec3(clamp(0.5 + pixel.r, 0.0, 1.0)), 1.0); break;
    }
    pixel *= tint;
    if (draw.srgb != 0 && pixel.a > 0.0) {
        vec3 encoded = clamp(pixel.rgb / pixel.a, 0.0, 1.0);
        vec3 linear = mix(encoded / 12.92, pow((encoded + 0.055) / 1.055, vec3(2.4)),
                          greaterThan(encoded, vec3(0.04045)));
        pixel.rgb = linear * pixel.a;
    }
    color = pixel;
}
