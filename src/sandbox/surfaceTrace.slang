#include "surfaceBox.slang"
void encode(float3 p,out float x[28]) {
    x[0]=p.x; x[1]=p.y; x[2]=p.z; x[27]=0;
    float3 sn,cs;
    sincos(p*3.14159265359,sn,cs);
    [ForceUnroll] for(uint k=0;k<4;k++) {
        [ForceUnroll] for(uint i=0;i<3;i++) {
            x[3+k*6+i*2]=sn[i];
            x[4+k*6+i*2]=cs[i];
        }
        sn=2*sn*cs;
        cs=2*cs*cs-1;
    }
}

#ifdef NATIVE_HALF
struct Pair { half4 lo,hi; };
struct Model { Pair blocks[253]; };
[[vk::binding(1,1)]] ConstantBuffer<Model> model;
half4 row(uint i) {
    Pair v=model.blocks[i>>1];
    return (i&1)!=0 ? v.hi : v.lo;
}
half4 activate(half4 x) {
    half4 e=exp(-abs(x));
    return x*select(x<0.0h,e,half4(1.0h))/(1.0h+e);
}
float field(float3 p,uint offset) {
    float x[28];
    encode(p,x);
    half4 input[7], hidden[8];
    [ForceUnroll] for(uint i=0;i<7;i++)
        input[i]=half4(float4(x[4*i],x[4*i+1],x[4*i+2],x[4*i+3]));
    [ForceUnroll] for(uint j=0;j<8;j++) {
        half4 z=row(224+j);
        [ForceUnroll] for(uint i=0;i<7;i++)
            [ForceUnroll] for(uint k=0;k<4;k++)
                z[k]+=dot(row(j*28+k*7+i),input[i]);
        hidden[j]=activate(z);
    }
    half result=row(504).x;
    [ForceUnroll] for(uint j=0;j<8;j++) {
        half4 z=row(488+j);
        [ForceUnroll] for(uint i=0;i<8;i++)
            [ForceUnroll] for(uint k=0;k<4;k++)
                z[k]+=dot(row(232+j*32+k*8+i),hidden[i]);
        result+=dot(row(496+j),activate(z));
    }
    return float(result);
}
#else
[[vk::binding(1,1)]] StructuredBuffer<uint> weights;
float2 pairAt(uint i) {
    uint v=weights[i];
    return spirv_asm { result:$$float2 = OpExtInst glsl450 UnpackHalf2x16 $v; };
}
float silu(float x) { return x/(1+exp(-x)); }
float field(float3 p,uint offset) {
    float x[28];
    encode(p,x);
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

#endif

float3 traceSurface(Surface s,float3 proxy) {
    float epsilon=s.trace.x;
    uint steps=s.meta.y;
#ifdef LIGHT
    float3 o=proxy;
    float3 d=normalize(mul(s.invModel,float4(-s.sun.xyz,0)).xyz);
    steps=min(steps,36u);
    epsilon=max(epsilon,min(1.25*epsilon,2.5/float(drawIndex.height)));
#else
    float3 o=mul(s.invModel,float4(s.eye.xyz,1)).xyz;
    float3 d=normalize(proxy-o);
    float cone=0.5*max(length(ddx(d)),length(ddy(d)));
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
    float factor=s.trace.y,last=t,prev=0;
    bool trial=false;
    for(uint j=0;j<steps && t<=end;j++) {
        float3 p=o+t*d;
        float value=field(p,s.meta.x);
        float f=abs(value);
        if(trial && (prev*value<0 || abs(prev)+f<t-last)) {
            factor=0.75;
            t=last+factor*abs(prev);
            trial=false;
            continue;
        }
#ifndef LIGHT
        epsilon=clamp(t*cone,s.trace.x,1.25*s.trace.x);
#endif
        if(f<=epsilon) return p;
        prev=value;
        last=t;
        if(t+factor*f>end && factor>1) factor=0.75;
        trial=factor>1;
        t+=factor*f;
    }
    discard;
    return 0;
}
