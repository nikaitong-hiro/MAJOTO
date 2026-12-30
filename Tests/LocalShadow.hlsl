#include "Frame.hlsli"
#include "LocalShadow.hlsli"
SamplerComparisonState pcf:register(s1);
Texture2D<float> sceneDepth:register(t1);
struct ScreenPoint { float4 p:SV_POSITION; float2 at:TEXCOORD; };
ScreenPoint vsMain(float3 p:POSITION,float2 uv:TEXCOORD){
    ScreenPoint o;
    o.p=float4(p.xy,.5,1.);
    o.at=p.xy;
    return o;
}
float4 psMain(ScreenPoint i):SV_TARGET{
    float3 spot=mjShadowOrigin+float3(i.at*float2(.29,.16),0.);
    float a=mjLocalCover(pcf,spot,clip[3].xyz,.081);
    float b=mjLocalCover(pcf,spot+float3(0,0,.6),clip[3].xyz,.081);
    return float4(a,b,sceneDepth.Load(int3(1024,1024,0)),1.);
}
