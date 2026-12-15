#include "surfaceTrace.slang"
float fragmentMain(Proxy v,out float depth : SV_Depth) : SV_Target {
    Surface s=instances[drawIndex.instance];
    float3 p=traceSurface(s,v.local);
    float4 clip=mul(s.vp,mul(s.model,float4(p,1)));
    depth=clip.z/clip.w;
    return 1;
}
