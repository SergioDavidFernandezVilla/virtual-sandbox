#version 450
layout(binding=0) uniform sampler2D mask;
layout(location=0) out vec4 color;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (texelFetch(mask,p,0).r < .5) discard;
    ivec2 limit = textureSize(mask,0)-1;
    float inner = 1.;
    for(int i=-2;i<=2;i+=2)
        for(int j=-2;j<=2;j+=2)
            inner=min(inner,texelFetch(mask,clamp(p+ivec2(i,j),ivec2(0),limit),0).r);
    color = vec4(1.,.72,.28,1.)*(1.-inner);
}
