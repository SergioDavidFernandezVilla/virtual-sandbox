#define LIGHT
#include "surfaceTrace.slang"
float fragmentMain(Proxy v) : SV_DepthLessEqual {
    Surface s=instances[drawIndex.instance];
    float3 p=traceSurface(s,v.local);
    float4 clip=mul(s.light,mul(s.model,float4(p,1)));
    return min(v.position.z,clip.z/clip.w);
}
