[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    if (summary[0] == 0) {
        float loss = 0;
        for (uint i=0; i<320; ++i) loss += samples[80*i+44];
        float weighted = 0;
        for (uint i=320; i<576; ++i) weighted += samples[80*i+79];
        summary[7] = asuint(loss/320 + weighted/256);
    }
    summary[0]++;
}
