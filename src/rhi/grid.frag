#version 450
layout(location=0) in vec2 ndc;
layout(push_constant) uniform Camera { mat4 inverseVP; mat4 vp; };
layout(location=0) out vec4 color;

float line(vec2 p) {
    vec2 w = max(fwidth(p),vec2(1e-6));
    vec2 d = abs(fract(p-.5)-.5)/w;
    return (1.-smoothstep(.05,1.,min(d.x,d.y))) * (1.-smoothstep(.3,1.,max(w.x,w.y)));
}
void main() {
    vec4 a = inverseVP * vec4(ndc,1,1);
    vec4 b = inverseVP * vec4(ndc,0,1);
    vec3 origin = a.xyz/a.w, ray = normalize(b.xyz/b.w-origin);
    float t = -origin.y / (abs(ray.y)<1e-6 ? 1e-6 : ray.y);
    vec3 p = origin + ray*t;
    vec4 clip = vp * vec4(p.x,0,p.z,1);
    float z = clip.z/clip.w;
    float ink = max(.24*line(p.xz), .48*line(p.xz/5.));
    vec2 axes = 1.-smoothstep(vec2(.2),vec2(1.5),abs(p.xz)/max(fwidth(p.xz),vec2(1e-6)));
    if (abs(ray.y)<1e-6 || t<=0 || z<=0 || z>1) discard;
    vec3 tint = mix(vec3(.73,.8,.87),vec3(.35,.61,1),axes.x);
    tint = mix(tint,vec3(.94,.36,.31),axes.y);
    float alpha = max(ink,.75*max(axes.x,axes.y))*(1.-smoothstep(10.,45.,t));
    color = vec4(tint*alpha,alpha);
    gl_FragDepth = z * .99998;
}
