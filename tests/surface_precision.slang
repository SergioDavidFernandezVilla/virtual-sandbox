#include "../src/sandbox/surfaceTrace.slang"
[[vk::binding(0,0)]] RWStructuredBuffer<float> samples;
[numthreads(64,1,1)]
void computeMain(uint3 id: SV_DispatchThreadID) {
    uint i=id.x*32;
    float3 p=float3(samples[i],samples[i+1],samples[i+2]);
    float x[28];
    encode(p,x);
    [ForceUnroll] for(uint j=3;j<27;j++) samples[i+j]=x[j];
    samples[i+27]=field(p,0);
}
