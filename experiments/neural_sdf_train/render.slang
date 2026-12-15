[[vk::binding(0)]] [vk::image_format("r32f")] RWTexture2D<float> field;
[[vk::binding(1)]] [vk::image_format("rgba8")] RWTexture2D<float4> final_out;
struct Params { float spacing; uint view_mode; };
[[vk::binding(2)]] ConstantBuffer<Params> params;

[numthreads(8,8,1)]
void computeMain(uint3 id : SV_DispatchThreadID) {
    uint w,h;
    field.GetDimensions(w,h);
    if (id.x>=w || id.y>=h) return;
    float d = field[id.xy];
    float2 diff = float2(field[min(id.xy+uint2(1,0),uint2(w-1,h-1))],
                         field[min(id.xy+uint2(0,1),uint2(w-1,h-1))]) - d;
    if (params.view_mode != 0) {
        uint2 lo = max(id.xy,uint2(1))-1;
        uint2 hi = min(id.xy+1,uint2(w-1,h-1));
        float2 delta = float2(field[uint2(hi.x,id.y)]-field[uint2(lo.x,id.y)],
                              field[uint2(id.x,hi.y)]-field[uint2(id.x,lo.y)]);
        float2 g = delta*(0.5*min(w,h))/max(float2(hi-lo),float2(1));
        float error = abs(sqrt(dot(g,g)+1e-8)-1);
        float3 c = lerp(float3(.035,.12,.23),float3(.05,.82,.73),saturate(error/.05));
        c = lerp(c,float3(1,.31,.08),smoothstep(.05,.15,error));
        float2 p = abs(2*(float2(id.xy)+.5)-float2(w,h))/min(w,h);
        if (max(p.x,p.y)>1) c = float3(.06,.075,.1);
        final_out[id.xy] = float4(c,1);
        return;
    }
    float px = max(length(diff),0.0001);
    float spacing = max(params.spacing,0.02);
    float line = abs(frac(d/spacing+0.5)-0.5)*spacing;
    float3 base = d<0 ? float3(0.045,0.49,0.54) : float3(0.095,0.19,0.34);
    float3 color = base * (0.5+0.65*exp(-abs(d)*2));
    color += (1-smoothstep(0.1,1.15,line/px))*float3(0.14,0.29,0.3);
    color = lerp(color,float3(1,0.83,0.48),1-smoothstep(0.95,2.1,abs(d)/px));
    final_out[id.xy] = float4(color,1);
}
