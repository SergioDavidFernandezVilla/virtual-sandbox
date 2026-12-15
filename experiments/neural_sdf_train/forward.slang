#include "network.slang"
[[vk::binding(1)]] StructuredBuffer<uint> settings;
[[vk::binding(2)]] RWStructuredBuffer<float> samples;

// Predictions at +X, -X, +Y, -Y share the same parameters.
[Differentiable]
float spatialNorm(float4 f, no_diff float h) {
    float2 g = (f.xz-f.yw)/(2*h);
    return sqrt(dot(g,g)+1e-8);
}

[Differentiable]
float penalty(float4 f, no_diff float h) {
    float e = spatialNorm(f,h)-1;
    return e*e;
}

float jitter(uint x) {
    x = (x^(x>>16))*0x7feb352du;
    x = (x^(x>>15))*0x846ca68bu;
    return float((x^(x>>16))>>8)/16777216.0;
}

float recordPrediction(uint i, float2 p) {
    Features x,a,b;
    float y = predict(p,x,a,b);
#ifndef EVALUATE_ONLY
    [ForceUnroll] for (uint j=0; j<16; ++j) {
        if (j<10) samples[80*i+j] = x.x[j];
        samples[80*i+10+j] = a.x[j];
        samples[80*i+26+j] = b.x[j];
    }
#endif
    samples[80*i+42] = y;
    return y;
}

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    stageWeights(weights,lane,64,20,500);
    float2 center = float2(0.13,-0.09);
    uint s = 80*i;
    float lambda = asfloat(settings[0]);
    if (i<320) {
        float angle = (float(i)-256)*6.28318530718/64;
        float2 p = i<256 ? (float2(i%16,i/16)+0.5)/8-1 :
                           center+0.56*float2(cos(angle),sin(angle));
        float y = recordPrediction(i,p);
        float target = i<256 ? length(p-center)-0.56 : 0;
        samples[s+44] = squaredError(y,target);
#ifndef EVALUATE_ONLY
        samples[s+45] = pullLoss(y,target)/320;
#endif
        return;
    }
    uint k = i-320;
    float h = asfloat(settings[1]);
    float2 shift = 0.5;
#ifndef EVALUATE_ONLY
    uint step = settings[2];
    uint seed = 6u + 512u*step + 2u*k;
    if (step>0) shift = float2(jitter(seed),jitter(seed+1));
#endif
    float2 q = ((float2(k%16,k/16)+shift)/8-1)*(1-h);
    float4 f;
    f.x = recordPrediction(i, q+float2(h,0));
    f.y = recordPrediction(i+256, q-float2(h,0));
    f.z = recordPrediction(i+512, q+float2(0,h));
    f.w = recordPrediction(i+768, q-float2(0,h));
    float n = spatialNorm(f,h);
    samples[s+43] = n;
    samples[s+44] = penalty(f,h);
    samples[s+79] = lambda*penalty(f,h);
#ifndef EVALUATE_ONLY
    var pair = diffPair(f,float4(0));
    if (lambda>0) bwd_diff(penalty)(pair,h,lambda/256);
    [ForceUnroll] for (uint j=0; j<4; ++j)
        samples[s+80*256*j+45] = pair.d[j];
#endif
}
