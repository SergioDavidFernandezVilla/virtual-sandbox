// VSBN v1: addresses are 32-bit words relative to the aligned payload.
[Differentiable]
float silu(float x) {
    if (x >= 0) return x / (1.0 + exp(-x));
    float t = exp(x);
    return x*t / (1.0+t);
}

float activation(float x, uint kind) {
    if (kind == 1) return max(0.0, x);
    if (kind == 2) return silu(x);
    if (kind == 3) return sin(x);
    return x;
}

[Differentiable]
float squaredError(float y, no_diff float target) {
    float e = y - target;
    return e * e;
}

float pullSilu(float x, float seed) {
    var pair = diffPair(x, 0.0);
    bwd_diff(silu)(pair, seed);
    return pair.d;
}

float pullLoss(float y, float target) {
    var pair = diffPair(y, 0.0);
    bwd_diff(squaredError)(pair, target, 1.0);
    return pair.d;
}

// One cooperative tile per workgroup. All lanes participate before bounds checks.
#ifndef VSB_TILE_WORDS
#define VSB_TILE_WORDS 500
#endif
groupshared float tile[VSB_TILE_WORDS];
void stageWeights(StructuredBuffer<float> model, uint lane, uint lanes, uint base, uint count) {
    for (uint i = lane; i < count; i += lanes) tile[i] = model[base+i];
    GroupMemoryBarrierWithGroupSync();
}

struct Features {
    float x[16];
};

Features fourierXY(float2 p, uint bands) {
    Features v = {};
    v.x[0] = p.x;
    v.x[1] = p.y;
    for (uint k = 0; k < bands; ++k) {
        float2 a = p * (3.14159265359 * float(1u << k));
        v.x[2+4*k] = sin(a.x);
        v.x[3+4*k] = cos(a.x);
        v.x[4+4*k] = sin(a.y);
        v.x[5+4*k] = cos(a.y);
    }
    return v;
}

float dense(Features v, uint row, uint width, uint bias) {
    float acc = tile[bias];
    [ForceUnroll] for (uint i = 0; i < 16; ++i)
        if (i < width) acc += tile[row+i] * v.x[i];
    return acc;
}

Features activate(Features pre, uint kind) {
    Features v;
    [ForceUnroll] for (uint i = 0; i < 16; ++i) v.x[i] = activation(pre.x[i], kind);
    return v;
}

// Generic scalar output for a v1 XY network. The specialized path above
// batches more rows per tile when the dimensions are known at compile time.
// The caller must use a uniform model and layer count across a workgroup.
float inferXY(StructuredBuffer<float> model, float2 p, uint lane, uint lanes, uint outputIndex) {
    float current[128];
    float next[128];
    current[0] = p.x;
    current[1] = p.y;
    uint bands = asuint(model[5]);
    for (uint k=0; k<bands; ++k) {
        float2 a = p * (3.14159265359 * float(1u << k));
        current[2+4*k] = sin(a.x);
        current[3+4*k] = cos(a.x);
        current[4+4*k] = sin(a.y);
        current[5+4*k] = cos(a.y);
    }
    for (uint l=0; l<asuint(model[3]); ++l) {
        uint d = 8+4*l;
        uint inputs = asuint(model[d]);
        uint outputs = asuint(model[d+1]);
        uint kind = asuint(model[d+2]);
        uint base = (asuint(model[2])+asuint(model[d+3]))/4;
        uint stride = (inputs+3u)&~3u;
        for (uint j=0; j<outputs; ++j) {
            GroupMemoryBarrierWithGroupSync();
            stageWeights(model,lane,lanes,base+j*stride,inputs);
            float z = model[base+outputs*stride+j];
            for (uint i=0; i<inputs; ++i) z += current[i]*tile[i];
            next[j] = activation(z,kind);
        }
        for (uint j=0; j<outputs; ++j) current[j] = next[j];
    }
    return current[outputIndex];
}
