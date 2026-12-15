[[vk::binding(0)]] StructuredBuffer<uint> summary;
[[vk::binding(1)]] RWStructuredBuffer<uint> settings;
struct Params { float lambda_eikonal; float eikonal_eps; uint steps_per_frame; uint view_mode; };
[[vk::binding(2)]] ConstantBuffer<Params> params;

[numthreads(1,1,1)]
void computeMain() {
    settings[0] = asuint(clamp(params.lambda_eikonal,0.0,1.0));
    settings[1] = asuint(clamp(params.eikonal_eps,1.0/1024,1.0/32));
    settings[2] = summary[0];
    settings[3] = min(params.view_mode,2u);
}
