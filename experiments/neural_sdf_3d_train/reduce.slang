#include "../../shaders/lib/neural_mlp.slang"
[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] RWStructuredBuffer<float> partials;
groupshared float sums[64];

[Differentiable]
float product(float weight, no_diff float inputValue) { return weight*inputValue; }

// The local weight derivative is independent of the primal weight.
float pullWeight(float seed, float x) {
    var pair = diffPair(0.0,0.0);
    bwd_diff(product)(pair,x,seed);
    return pair.d;
}

// Outer product of the local adjoint and the previous layer's output.
float gradient(uint w, uint s) {
    if (w < 896) return w%28 < 27 ? pullWeight(samples[s+92+w/28],samples[s+w%28]) : 0;
    if (w < 928) return samples[s+92+w-896];
    if (w < 1952) return pullWeight(samples[s+124+(w-928)/32],silu(samples[s+28+w%32]));
    if (w < 1984) return samples[s+124+w-1952];
    if (w < 2016) return pullWeight(samples[s+158],silu(samples[s+60+w-1984]));
    return w == 2016 ? samples[s+158] : 0;
}

[numthreads(64,1,1)]
void computeMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint i = 64*group.y+lane;
    float sum = gradient(group.x,i*160);
    [ForceUnroll] for (uint j=0; j<4; ++j)
        sum += gradient(group.x,(256+i+256*j)*160);
    sums[lane] = sum;
    GroupMemoryBarrierWithGroupSync();
    for (uint n=32; n>0; n>>=1) {
        if (lane<n) sums[lane] += sums[lane+n];
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0) partials[4*group.x+group.y] = sums[0];
}
