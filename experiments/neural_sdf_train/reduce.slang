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
    if (w < 192) return w%12 < 10 ? pullWeight(samples[s+62+w/12],samples[s+w%12]) : 0;
    if (w < 208) return samples[s+62+w-192];
    if (w < 464) return pullWeight(samples[s+46+(w-208)/16],silu(samples[s+10+w%16]));
    if (w < 480) return samples[s+46+w-464];
    if (w < 496) return pullWeight(samples[s+45],silu(samples[s+26+w-480]));
    return w == 496 ? samples[s+45] : 0;
}

[numthreads(64,1,1)]
void computeMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint i = 64*group.y+lane;
    float sum = gradient(group.x,i*80);
    if (i<64) sum += gradient(group.x,(256+i)*80);
    [ForceUnroll] for (uint j=0; j<4; ++j)
        sum += gradient(group.x,(320+i+256*j)*80);
    sums[lane] = sum;
    GroupMemoryBarrierWithGroupSync();
    for (uint n=32; n>0; n>>=1) {
        if (lane<n) sums[lane] += sums[lane+n];
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane == 0) partials[4*group.x+group.y] = sums[0];
}
