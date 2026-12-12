#include "network.slang"
[[vk::binding(1)]] [vk::image_format("r32f")] RWTexture2D<float> field;

[numthreads(8,8,1)]
void computeMain(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    stageWeights(weights, lane, 64, 20, 500);
    uint w,h;
    field.GetDimensions(w,h);
    if (id.x>=w || id.y>=h) return;
    float2 p = (2.0*(float2(id.xy)+0.5)-float2(w,h))/float(min(w,h));
    Features x,a,b;
    // Beyond the training square, continue the boundary value radially.
    float2 q = p / max(1.0, max(abs(p.x),abs(p.y)));
    field[id.xy] = predict(q,x,a,b) + length(p-q);
}
