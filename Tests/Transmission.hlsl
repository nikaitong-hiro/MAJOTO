#include "Frame.hlsli"
#define MAJOTO_FILTER_LIGHT
#include "CharacterLight.hlsli"
struct ScreenPoint{float4 p:SV_POSITION;float2 at:TEXCOORD;};
ScreenPoint vsMain(float3 p:POSITION){
    ScreenPoint o;o.p=float4(p.xy,.5,1.);o.at=p.xy;return o;
}
float4 psMain(ScreenPoint i):SV_TARGET{
    float3 position=mjShadowOrigin+float3(i.at*float2(.32,.18),options.x);
    if(options.y>0.){
        float3 v=options.y>1.?clip[3].xyz:normalize(float3(.8,0,-1));
        float3 n=normalize(float3(1,0,.5));
        return float4(mjFibreScatter(0.,1.,position,n,v,clip[3].xyz,(uint)options.z,1.),1.);
    }
    return float4(1.-mjFilterCover(position,clip[3].xyz,(uint)options.z),1.);
}
