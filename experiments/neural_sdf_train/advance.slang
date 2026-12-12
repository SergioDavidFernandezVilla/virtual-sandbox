[[vk::binding(0)]] StructuredBuffer<float> samples;
[[vk::binding(1)]] RWStructuredBuffer<uint> summary;

[numthreads(1,1,1)]
void computeMain() {
    if (summary[0] == 0) {
        float loss = 0;
        for (uint i=0; i<256; ++i) loss += samples[80*i+44];
        summary[7] = asuint(loss/256.0);
    }
    summary[0]++;
}
