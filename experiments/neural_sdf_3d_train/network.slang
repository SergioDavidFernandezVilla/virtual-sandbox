#define VSB_TILE_WORDS 2020
#include "../../shaders/lib/neural_mlp.slang"
[[vk::binding(0)]] StructuredBuffer<float> weights;
struct Layer { float v[32]; };

float predict(float3 p, out Layer x, out Layer a, out Layer b) {
    x = {};
    [ForceUnroll] for (uint i=0;i<3;i++) x.v[i]=p[i];
    [ForceUnroll] for (uint k=0;k<4;k++) {
        float3 angle = p*(3.14159265359*float(1u<<k));
        [ForceUnroll] for(uint i=0;i<3;i++) {
            x.v[3+k*6+i*2]=sin(angle[i]);
            x.v[4+k*6+i*2]=cos(angle[i]);
        }
    }
    Layer hidden;
    for(uint j=0;j<32;j++) {
        float z=tile[896+j];
        [ForceUnroll] for(uint i=0;i<27;i++) z+=tile[28*j+i]*x.v[i];
        a.v[j]=z;
        hidden.v[j]=silu(z);
    }
    float result=tile[2016];
    for(uint j=0;j<32;j++) {
        float z=tile[1952+j];
        [ForceUnroll] for(uint i=0;i<32;i++) z+=tile[928+j*32+i]*hidden.v[i];
        b.v[j]=z;
        result+=tile[1984+j]*silu(z);
    }
    return result;
}

static const float3 K[4]={float3(1,-1,-1),float3(-1,-1,1),float3(-1,1,-1),float3(1,1,1)};
[Differentiable]
float3 tetra(float4 f, no_diff float h) {
    return (K[0]*f.x+K[1]*f.y+K[2]*f.z+K[3]*f.w)/(4*h);
}
