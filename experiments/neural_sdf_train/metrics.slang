[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] StructuredBuffer<float> partials;
[[vk::binding(2)]] StructuredBuffer<float> ranges;
[[vk::binding(3)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    float lo = 3.402823e38, hi = -lo, loss = 0, norm = 0;
    uint nans = 0, infs = 0;
    for (uint i=0; i<256; ++i) {
        lo = min(lo,ranges[4*i]);
        hi = max(hi,ranges[4*i+1]);
        nans += uint(ranges[4*i+2]);
        infs += uint(ranges[4*i+3]);
        loss += samples[80*i+44];
    }
    for (uint k=0; k<500; ++k) norm += partials[4*k]*partials[4*k];
    summary[1] = asuint(loss/256.0);
    summary[2] = asuint(sqrt(norm));
    summary[3] = asuint(lo);
    summary[4] = asuint(hi);
    summary[5] = nans + uint(isnan(loss)) + uint(isnan(norm));
    summary[6] = infs + uint(isinf(loss)) + uint(isinf(norm));
    if (summary[0] == 0) summary[7] = summary[1];
}
