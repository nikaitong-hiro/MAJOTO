#include "Frame.hlsli"
#include "ShadowAtlas.hlsli"
Texture2D<float4> atlasMask:register(t0);
SamplerState wrapSampler:register(s0);
struct Point {
    float4 p:SV_POSITION;
    float2 uv:TEXCOORD;
    float4 bounds:SV_ClipDistance0;
};
Point vsMain(float3 p:POSITION,float2 uv:TEXCOORD){
    Point o;
    float3 q=mjAtlasProject(mul(model,float4(p,1.)).xyz,clip[3].xyz);
    float2 centre=mjAtlasCentre((uint)options.z);
    o.bounds=float4(1.-q.xy,1.+q.xy);
    o.p=float4(q.xy*.5+(centre-.5)*float2(2,-2),q.z,1.);
    o.uv=uv;
    return o;
}
#ifndef MAJOTO_FILTER_CASTER
void psMain(Point i){
    float2 uv=options.w>.5?clamp(i.uv,.001,.999):i.uv;
    if(atlasMask.Sample(wrapSampler,uv).a<options.y)discard;
}
#endif
