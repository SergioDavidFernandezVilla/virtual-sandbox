[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] StructuredBuffer<float> partials;
[[vk::binding(2)]] StructuredBuffer<float> ranges;
[[vk::binding(3)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    float lo = 3.402823e38, hi = -lo, loss = 0, norm = 0;
    float eik = 0, weighted = 0, mean = 0, err = 0;
    uint nans = 0, infs = 0;
    for (uint i=0; i<256; ++i) {
        lo = min(lo,ranges[4*i]);
        hi = max(hi,ranges[4*i+1]);
        nans += uint(ranges[4*i+2]);
        infs += uint(ranges[4*i+3]);
        uint s = 160*(256+i);
        float n = samples[s+156];
        mean += n;
        err += abs(n-1);
        eik += samples[s+157];
        weighted += samples[s+159];
    }
    for (uint k=0; k<2020; ++k) norm += partials[4*k]*partials[4*k];
    for (uint i=0; i<256; ++i) loss += samples[160*i+157];
    summary[8] = asuint(loss/256);
    summary[9] = asuint(eik/256);
    summary[10] = asuint(mean/256);
    summary[11] = asuint(err/256);
    loss = loss/256 + weighted/256;
    summary[1] = asuint(loss);
    summary[2] = asuint(sqrt(norm));
    summary[3] = asuint(lo);
    summary[4] = asuint(hi);
    summary[5] = nans + uint(isnan(loss)) + uint(isnan(norm));
    summary[6] = infs + uint(isinf(loss)) + uint(isinf(norm));
    summary[12] = uint(summary[5]+summary[6] != 0);
    if (summary[0] == 0) summary[7] = summary[1];
}
