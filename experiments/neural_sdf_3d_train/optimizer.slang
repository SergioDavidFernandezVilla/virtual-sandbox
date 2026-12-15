[[vk::binding(0)]] RWStructuredBuffer<float> partials;
[[vk::binding(1)]] StructuredBuffer<uint> summary;
[[vk::binding(2)]] RWStructuredBuffer<float> weights;
[[vk::binding(3)]] RWStructuredBuffer<float> moments;
struct Params { float learning_rate; };
[[vk::binding(4)]] ConstantBuffer<Params> params;

[numthreads(64,1,1)]
void computeMain(uint i : SV_DispatchThreadID) {
    if (i >= 2017 || (i < 896 && i%28 >= 27)) return;
    uint p = 4*i;
    float g = partials[p]+partials[p+1]+partials[p+2]+partials[p+3];
    // Reuse the first partial after the reduction, keeping four SSBOs per stage.
    partials[p] = g;
    float t = float(summary[0]+1);
    float m = 0.9*moments[2*i] + 0.1*g;
    float v = 0.999*moments[2*i+1] + 0.001*g*g;
    moments[2*i] = m;
    moments[2*i+1] = v;
    weights[20+i] -= clamp(params.learning_rate,0.0,0.1)*min(1.,8192./t)*(m/(1-pow(0.9,t))) /
                     (sqrt(v/(1-pow(0.999,t)))+1e-8);
}
