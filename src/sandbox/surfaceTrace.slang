#include "surfaceBox.slang"
[[vk::binding(1,1)]] StructuredBuffer<uint> weights;
float2 pairAt(uint i) {
    uint v=weights[i];
    return spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $v; };
}
float silu(float x) { return x/(1+exp(-x)); }
float field(float3 p,uint offset) {
    float x[28];
    x[0]=p.x; x[1]=p.y; x[2]=p.z; x[27]=0;
    [ForceUnroll] for(uint k=0;k<4;k++) {
        float3 a=p*(3.14159265359*float(1u<<k));
        [ForceUnroll] for(uint i=0;i<3;i++) {
            x[3+k*6+i*2]=sin(a[i]);
            x[4+k*6+i*2]=cos(a[i]);
        }
    }
    float2 hidden[16];
    for(uint j=0;j<16;j++) {
        float2 z=pairAt(offset+448+j);
        [ForceUnroll] for(uint i=0;i<14;i++) {
            float2 v=float2(x[i*2],x[i*2+1]);
            z.x+=dot(pairAt(offset+j*28+i),v);
            z.y+=dot(pairAt(offset+j*28+14+i),v);
        }
        hidden[j]=float2(silu(z.x),silu(z.y));
    }
    float f=pairAt(offset+1008).x;
    for(uint j=0;j<16;j++) {
        float2 z=pairAt(offset+976+j);
        [ForceUnroll] for(uint i=0;i<16;i++) {
            z.x+=dot(pairAt(offset+464+j*32+i),hidden[i]);
            z.y+=dot(pairAt(offset+480+j*32+i),hidden[i]);
        }
        f+=dot(pairAt(offset+992+j),float2(silu(z.x),silu(z.y)));
    }
    return f;
}

float3 traceSurface(Surface s,float3 proxy) {
    float epsilon=s.trace.x;
    uint steps=s.meta.y;
#ifdef LIGHT
    float3 o=proxy;
    float3 d=normalize(mul(s.invModel,float4(-s.sun.xyz,0)).xyz);
    steps=min(steps,40u);
#else
    float3 o=mul(s.invModel,float4(s.eye.xyz,1)).xyz;
    float3 d=normalize(proxy-o);
#endif
    float t=0, end=1e30;
#ifndef LIGHT
    t=s.trace.z/mul(s.vp,mul(s.model,float4(d,0))).w;
#endif
    [ForceUnroll] for(int i=0;i<3;i++) {
        if(abs(d[i])<1e-9) {
            if(abs(o[i])>1.00001) discard;
        } else {
            float2 ab=(float2(-1,1)-o[i])/d[i];
            t=max(t,min(ab.x,ab.y));
            end=min(end,max(ab.x,ab.y));
        }
    }
    for(uint j=0;j<steps && t<=end;j++) {
        float3 p=o+t*d;
        float f=abs(field(p,s.meta.x));
        if(f<=epsilon) return p;
        t+=f*s.trace.y;
    }
    discard;
    return 0;
}
