#include "network.slang"
[[vk::binding(1)]] RWStructuredBuffer<float> samples;

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    stageWeights(weights, lane, 64, 20, 500);
    float2 p = (float2(i%16, i/16)+0.5)/8.0 - 1.0;
    Features x, a, b;
    float y = predict(p, x, a, b);
    float target = length(p - float2(0.13,-0.09)) - 0.56;
    uint s = 80*i;
    [ForceUnroll] for (uint j=0; j<16; ++j) {
        if (j<10) samples[s+j] = x.x[j];
        samples[s+10+j] = a.x[j];
        samples[s+26+j] = b.x[j];
    }
    samples[s+42] = y;
    samples[s+43] = target;
    samples[s+44] = squaredError(y, target);
}
