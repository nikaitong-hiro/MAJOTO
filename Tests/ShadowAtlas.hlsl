#include "Frame.hlsli"
#include "ShadowAtlas.hlsli"
SamplerComparisonState pcf:register(s1);
Texture2D<float> sceneDepth:register(t1);
struct ScreenPoint{float4 p:SV_POSITION;float2 at:TEXCOORD;};
ScreenPoint vsMain(float3 p:POSITION){
    ScreenPoint o;o.p=float4(p.xy,.5,1.);o.at=p.xy;return o;
}
float4 psMain(ScreenPoint i):SV_TARGET{
    float3 spot=mjShadowOrigin+float3(i.at*float2(.32,.18),0);
    float cover=mjAtlasCover(pcf,spot,clip[3].xyz,(uint)options.z);
    float local=mjBlockers.Load(int3(1024,1024,0));
    return float4(cover,local,sceneDepth.Load(int3(1024,1024,0)),1.);
}
