const float pi = 3.14159265359;
vec3 faceDirection(ivec3 p, int edge) {
    vec2 uv = (vec2(p.xy) + 0.5) * (2.0 / float(edge)) - 1.0;
    if (p.z == 0) return normalize(vec3(1.0, -uv.y, -uv.x));
    if (p.z == 1) return normalize(vec3(-1.0, -uv.y, uv.x));
    if (p.z == 2) return normalize(vec3(uv.x, 1.0, uv.y));
    if (p.z == 3) return normalize(vec3(uv.x, -1.0, -uv.y));
    if (p.z == 4) return normalize(vec3(uv.x, -uv.y, 1.0));
    return normalize(vec3(-uv.x, -uv.y, -1.0));
}
vec2 hammersley(uint i, uint count) {
    return vec2(float(i) / float(count), float(bitfieldReverse(i)) * 2.3283064365386963e-10);
}
vec3 ggx(vec2 xi, float roughness) {
    float a = roughness * roughness;
    float cosTheta = sqrt((1.0 - xi.y) / (1.0 + (a * a - 1.0) * xi.y));
    float sine = sqrt(max(1.0 - cosTheta * cosTheta, 0.0));
    float phi = 2.0 * pi * xi.x;
    return vec3(cos(phi) * sine, sin(phi) * sine, cosTheta);
}
