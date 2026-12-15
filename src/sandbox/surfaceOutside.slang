#include "surfaceTrace.slang"
struct Light { float4 position_type, color_intensity, range; };
struct Lights { Light lights[8]; };
struct Header { float4x4 lightSpace; float4 shadow, sun, post; };
[[vk::binding(2)]] ConstantBuffer<Lights> lightingData;
[[vk::binding(3)]] StructuredBuffer<Header> headers;
[[vk::binding(4)]] Sampler2D shadow_map;
[[vk::binding(6)]] SamplerCube environment_diffuse;
[[vk::binding(7)]] SamplerCube environment_specular;
[[vk::binding(8)]] Sampler2D environment_brdf;
#define pbr headers[0]
static const float pi = 3.14159265359;
float3 fresnel(float cosine, float3 f0) {
    return f0 + (1.0 - f0) * pow(1.0 - cosine, 5.0);
}

float distribution(float nh, float roughness) {
    float a2 = pow(roughness, 4.0);
    float denom = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / max(pi * denom * denom, 1e-7);
}

float visibility(float nv, float nl, float roughness) {
    float a2 = pow(roughness, 4.0);
    float lv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float ll = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(lv + ll, 1e-5);
}

float shadowVisibility(float3 normal,float3 worldPosition) {
    float4 clip = mul(pbr.lightSpace,float4(worldPosition + normal * pbr.shadow.y, 1));
    float2 coord = clip.xy * 0.5 + 0.5;
    if (any(coord<0) || any(coord>=1) ||
        clip.z <= 0.0 || clip.z >= 1.0)
        return 1.0;
    int2 size; shadow_map.GetDimensions(size.x,size.y);
    int2 center = int2(coord * float2(size));
    float result = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x) {
            int2 pixel = center + int2(x, y);
            if (any(pixel<0) || any(pixel>=size)) {
                result += 1.0;
                continue;
            }
            float depth = shadow_map.SampleLevel( (float2(pixel) + 0.5) / float2(size),0).r;
            result += float(clip.z + pbr.shadow.x >= depth);
        }
    return result / 9.0;
}


#ifdef INSIDE
#define DEPTH SV_Depth
#else
#define DEPTH SV_DepthLessEqual
#endif
struct Fragment {
    [[vk::location(0)]] float4 color : SV_Target0;
#ifdef SELECTION
    [[vk::location(1)]] float coverage : SV_Target1;
#endif
};
Fragment fragmentMain(Proxy input,out float depth : DEPTH) {
    Fragment result;
#ifdef SELECTION
    result.coverage=float(drawIndex.selected);
#endif
    Surface s=instances[drawIndex.instance];
    float3 pos=traceSurface(s,input.local);
    float3 worldPosition=mul(s.model,float4(pos,1)).xyz;
    float4 clip=mul(s.vp,float4(worldPosition,1));
    depth=clip.z/clip.w;
#ifndef INSIDE
    depth=min(input.position.z,depth);
#endif
    static const float3 K[4]={float3(1,-1,-1),float3(-1,-1,1),float3(-1,1,-1),float3(1,1,1)};
    float3 gradient=0;
    for(uint j=0;j<4;++j) gradient+=K[j]*field(pos+K[j]/128.0,s.meta.x);
    float3 n=normalize(mul(gradient,(float3x3)s.invModel));
    float3 base=s.base.xyz;
    float metallic=s.factors.x, roughness=max(.05,s.factors.y);
    float3 v=normalize(s.eye.xyz-worldPosition);
    float nv = max(dot(n, v), 1e-4);
    float3 f0 = lerp(float3(0.04), base, metallic);
    float3 lighting = float3(0);
    for (uint i = 0; i < min(s.meta.z, 8u); ++i) {
        Light light = lightingData.lights[i];
        bool isPoint = light.position_type.w > 0.5;
        float3 offset = isPoint ? light.position_type.xyz - worldPosition : -light.position_type.xyz;
        float distanceToLight = max(length(offset), 1e-4);
        float3 l = offset / distanceToLight;
        float nl = max(dot(n, l), 0.0);
        if (nl <= 0.0) continue;
        float3 halfway = v + l;
        float3 h = halfway * rsqrt(max(dot(halfway, halfway), 1e-8));
        float3 f = fresnel(clamp(dot(v, h), 0.0, 1.0), f0);
        float3 specular = f * distribution(max(dot(n, h), 0.0), roughness) * visibility(nv, nl, roughness);
        float3 diffuse = (1.0 - f) * (1.0 - metallic) * base / pi;
        float fade = isPoint ? max(1.0 - pow(distanceToLight / light.range.x, 4.0), 0.0) : 1.0;
        float power = isPoint ? fade * fade / max(distanceToLight * distanceToLight, 0.01) : 1.0;
        float shadow = int(i) == int(pbr.shadow.z) ? shadowVisibility(n,worldPosition) : 1.0;
        lighting += (diffuse + specular) * light.color_intensity.rgb * light.color_intensity.w * nl * power * shadow;
    }
    float3 f = f0 + (max(float3(1.0 - roughness), f0) - f0) * pow(1.0 - nv, 5.0);
    float3 diffuse = environment_diffuse.SampleLevel(n,0).rgb * base * (1.0 - f) * (1.0 - metallic);
    uint w,h,levels; environment_specular.GetDimensions(0,w,h,levels);
    float lastMip=float(levels-1);
    float3 spec = environment_specular.SampleLevel( reflect(-v, n), roughness * lastMip).rgb;
    float2 brdf = environment_brdf.SampleLevel(float2(nv, roughness),0).rg;
    result.color=float4(lighting+(diffuse+spec*(f0*brdf.x+brdf.y))*pbr.sun.w*s.factors.z+s.emission.xyz,1);
    return result;
}
