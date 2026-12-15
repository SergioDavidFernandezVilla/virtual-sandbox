struct Surface {
    float4x4 model, invModel, vp, light;
    float4 eye, sun, base, emission, factors, trace;
    uint4 meta;
};
[[vk::binding(0,1)]] StructuredBuffer<Surface> instances;
struct DrawIndex { uint instance, selected, height; };
[[vk::push_constant]] ConstantBuffer<DrawIndex> drawIndex;
struct Proxy {
    float4 position : SV_Position;
    float3 local : TEXCOORD0;
};
Proxy vertexMain(uint vertex : SV_VulkanVertexID) {
    static const uint corners[36] = {
        0,2,3, 0,3,1, 4,5,7, 4,7,6,
        0,4,6, 0,6,2, 1,3,7, 1,7,5,
        0,1,5, 0,5,4, 2,6,7, 2,7,3
    };
    Surface s=instances[drawIndex.instance];
    uint c=corners[vertex] ^ s.meta.w;
    Proxy v;
    v.local=float3(c&1,(c>>1)&1,(c>>2)&1)*2-1;
    float4 w=mul(s.model,float4(v.local,1));
#ifdef LIGHT
    v.position=mul(s.light,w);
#else
    v.position=mul(s.vp,w);
#endif
    return v;
}
