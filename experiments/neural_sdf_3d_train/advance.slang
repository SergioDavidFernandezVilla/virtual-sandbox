[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    if (summary[0] == 0) {
        float loss = 0;
        for (uint i=0; i<256; ++i) loss += samples[160*i+157];
        float weighted = 0;
        for (uint i=256; i<512; ++i) weighted += samples[160*i+159];
        summary[7] = asuint(loss/256 + weighted/256);
    }
    summary[0]++;
}
