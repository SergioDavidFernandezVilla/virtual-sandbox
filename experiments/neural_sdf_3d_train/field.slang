#include "network.slang"
[[vk::binding(1)]] StructuredBuffer<uint> settings;
[[vk::binding(2)]] [vk::image_format("r32f")] RWTexture2D<float> field;
struct Params { uint slice_axis; float slice_pos; };
struct Camera {
    float4x4 view, proj, view_proj, inv_view_proj;
    float4 position_fov, forward_near;
};
[[vk::binding(3)]] ConstantBuffer<Params> params;
[[vk::binding(4)]] ConstantBuffer<Camera> camera;

float sdf(float3 p) {
    Layer x,a,b;
    return predict(p,x,a,b);
}
float3 gradient(float3 p,float h) {
    float4 f;
    for(uint j=0;j<4;j++) f[j]=sdf(p+h*K[j]);
    return tetra(f,h);
}
float trace(float2 uv,float h) {
    float4 nearPoint=mul(camera.inv_view_proj,float4(uv,1,1));
    float3 ro=camera.position_fov.xyz;
    float3 rd=normalize(nearPoint.xyz/nearPoint.w-ro);
    float3 a=(-1-ro)/rd, b=(1-ro)/rd;
    float3 lo=min(a,b), hi=max(a,b);
    float t=max(0.,max(lo.x,max(lo.y,lo.z)));
    float end=min(hi.x,min(hi.y,hi.z));
    for(uint i=0;i<64 && t<=end;i++) {
        float3 p=ro+t*rd;
        float d=sdf(p);
        if(abs(d)<.002) {
            float3 g=gradient(p,h);
            float3 n=g*rsqrt(dot(g,g)+1e-8);
            return .15+.75*saturate(dot(n,normalize(float3(-.4,.85,.5))))+
                .22*pow(1-saturate(dot(n,-rd)),3);
        }
        t+=.72*abs(d);
    }
    return -1;
}

[numthreads(8,8,1)]
void computeMain(uint3 id: SV_DispatchThreadID,uint lane: SV_GroupIndex) {
    stageWeights(weights,lane,64,20,2020);
    uint w,h;
    field.GetDimensions(w,h);
    if(id.x>=w || id.y>=h) return;
    float2 pixel=2*(float2(id.xy)+.5)-float2(w,h);
    float stepSize=asfloat(settings[1]);
    if(settings[3]==0) {
        field[id.xy]=trace(pixel/float2(w,h),stepSize);
        return;
    }
    float2 q=clamp(pixel/min(w,h),-1.,1.);
    float3 p=float3(q,clamp(params.slice_pos,-1.,1.));
    if(params.slice_axis==0) p=p.zxy;
    if(params.slice_axis==1) p=p.xzy;
    if(settings[3]==1) field[id.xy]=sdf(p);
    else {
        float3 g=gradient(clamp(p,-1+stepSize,1-stepSize),stepSize);
        field[id.xy]=abs(sqrt(dot(g,g)+1e-8)-1);
    }
}
