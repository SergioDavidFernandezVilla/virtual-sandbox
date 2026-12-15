#include "network.slang"
[[vk::binding(1)]] RWStructuredBuffer<float> samples;

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    stageWeights(weights, lane, 64, 20, 2020);
    uint s = 160*i;
    float dy = samples[s+158];
    float db[32];
    [ForceUnroll] for (uint j=0; j<32; ++j) {
        db[j] = pullSilu(samples[s+60+j], dy*tile[1984+j]);
        samples[s+124+j] = db[j];
    }
    [ForceUnroll] for (uint k=0; k<32; ++k) {
        float seed = 0;
        [ForceUnroll] for (uint j=0; j<32; ++j) seed += db[j]*tile[928+32*j+k];
        samples[s+92+k] = pullSilu(samples[s+28+k], seed);
    }
}
