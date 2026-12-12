#include "network.slang"
[[vk::binding(1)]] RWStructuredBuffer<float> samples;

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    stageWeights(weights, lane, 64, 20, 500);
    uint s = 80*i;
    float dy = pullLoss(samples[s+42], samples[s+43]);
    samples[s+45] = dy;
    float db[16];
    [ForceUnroll] for (uint j=0; j<16; ++j) {
        db[j] = pullSilu(samples[s+26+j], dy*tile[480+j]);
        samples[s+46+j] = db[j];
    }
    [ForceUnroll] for (uint k=0; k<16; ++k) {
        float seed = 0;
        [ForceUnroll] for (uint j=0; j<16; ++j) seed += db[j]*tile[208+16*j+k];
        samples[s+62+k] = pullSilu(samples[s+10+k], seed);
    }
}
