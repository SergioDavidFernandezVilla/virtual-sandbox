[[vk::binding(0)]] [vk::image_format("r32f")] RWTexture2D<float> field;
[[vk::binding(1)]] RWStructuredBuffer<float> ranges;
groupshared float4 stats[64];

float4 mergeStats(float4 a, float4 b) {
    return float4(min(a.x,b.x),max(a.y,b.y),a.zw+b.zw);
}

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID, uint group : SV_GroupID, uint lane : SV_GroupIndex) {
    uint w,h;
    field.GetDimensions(w,h);
    float4 value = float4(3.402823e38,-3.402823e38,0,0);
    for (uint j=i; j<w*h; j+=256*64) {
        float x = field[uint2(j%w,j/w)];
        if (isnan(x)) value.z++;
        else if (isinf(x)) value.w++;
        else value.xy = float2(min(value.x,x),max(value.y,x));
    }
    stats[lane] = value;
    GroupMemoryBarrierWithGroupSync();
    for (uint n=32; n>0; n>>=1) {
        if (lane<n) stats[lane] = mergeStats(stats[lane],stats[lane+n]);
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane<4) ranges[4*group+lane] = stats[0][lane];
}
