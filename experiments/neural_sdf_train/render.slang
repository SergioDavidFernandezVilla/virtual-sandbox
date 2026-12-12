[[vk::binding(0)]] [vk::image_format("r32f")] RWTexture2D<float> field;
[[vk::binding(1)]] [vk::image_format("rgba8")] RWTexture2D<float4> final_out;
struct Params { float spacing; };
[[vk::binding(2)]] ConstantBuffer<Params> params;

[numthreads(8,8,1)]
void computeMain(uint3 id : SV_DispatchThreadID) {
    uint w,h;
    field.GetDimensions(w,h);
    if (id.x>=w || id.y>=h) return;
    float d = field[id.xy];
    float2 diff = float2(field[min(id.xy+uint2(1,0),uint2(w-1,h-1))],
                         field[min(id.xy+uint2(0,1),uint2(w-1,h-1))]) - d;
    float px = max(length(diff),0.0001);
    float spacing = max(params.spacing,0.02);
    float line = abs(frac(d/spacing+0.5)-0.5)*spacing;
    float3 base = d<0 ? float3(0.045,0.49,0.54) : float3(0.095,0.19,0.34);
    float3 color = base * (0.5+0.65*exp(-abs(d)*2));
    color += (1-smoothstep(0.1,1.15,line/px))*float3(0.14,0.29,0.3);
    color = lerp(color,float3(1,0.83,0.48),1-smoothstep(0.95,2.1,abs(d)/px));
    final_out[id.xy] = float4(color,1);
}
