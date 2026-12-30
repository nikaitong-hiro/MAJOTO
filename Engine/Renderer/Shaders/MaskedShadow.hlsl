#include "Frame.hlsli"
#include "LocalShadow.hlsli"

Texture2D<float4> baseColor:register(t0);
SamplerState wrapSampler:register(s0);
struct MaskPoint{float4 p:SV_POSITION;float2 uv:TEXCOORD;};
MaskPoint vsMain(float3 p:POSITION,float2 uv:TEXCOORD){
    MaskPoint o;
    float3 world=mul(model,float4(p,1.)).xyz;
    o.p=float4(mjLocalProject(world,clip[3].xyz),1.);
    o.uv=uv;
    return o;
}
void psMain(MaskPoint i){
    if(baseColor.Sample(wrapSampler,i.uv).a<options.w)discard;
}
