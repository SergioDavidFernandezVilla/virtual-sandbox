#include "network.slang"
[[vk::binding(1)]] StructuredBuffer<uint> settings;
[[vk::binding(2)]] StructuredBuffer<float4> dataset;
[[vk::binding(3)]] RWStructuredBuffer<float> samples;

[Differentiable]
float penalty(float4 f, no_diff float h) {
    float3 g=tetra(f,h);
    float e=sqrt(dot(g,g)+1e-8)-1;
    return e*e;
}

float recordPrediction(uint i,float3 p) {
    Layer x,a,b;
    float y=predict(p,x,a,b);
#ifndef EVALUATE_ONLY
    for(uint j=0;j<32;j++) {
        if(j<27) samples[i+j]=x.v[j];
        samples[i+28+j]=a.v[j];
        samples[i+60+j]=b.v[j];
    }
#endif
    return y;
}

[numthreads(64,1,1)]
void computeMain(uint i: SV_DispatchThreadID,uint lane: SV_GroupIndex) {
    stageWeights(weights,lane,64,20,2020);
#ifdef EVALUATE_ONLY
    uint base=256*512;
#else
    uint base=(settings[2]%256)*512;
#endif
    float4 data=dataset[base+i];
    uint s=i*160;
    float y=recordPrediction(s,data.xyz);
    samples[s+157]=squaredError(y,data.w);
    samples[s+158]=pullLoss(y,data.w)/256;
    float h=asfloat(settings[1]);
    float lambda=asfloat(settings[0]);
    float3 p=dataset[base+i+256].xyz;
    float4 f;
    s+=256*160;
    for(uint j=0;j<4;j++)
        f[j]=recordPrediction(s+j*256*160,p+h*K[j]);
    float3 g=tetra(f,h);
    samples[s+156]=sqrt(dot(g,g)+1e-8);
    samples[s+157]=penalty(f,h);
    samples[s+159]=lambda*penalty(f,h);
#ifndef EVALUATE_ONLY
    var pair=diffPair(f,float4(0));
    bwd_diff(penalty)(pair,h,lambda/256);
    for(uint j=0;j<4;j++) samples[s+j*256*160+158]=pair.d[j];
#endif
}
