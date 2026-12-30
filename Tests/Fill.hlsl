#include "Fill.hlsli"
float4 psMain(float4 p:SV_Position):SV_Target{
    uint lane=uint(p.x)/64;
    float3 base=float3(.85,.85,.85);
    if(p.y<128.){
        float2 face=float2((p.x-256.)/128.,(64.-p.y)/85.-.465);
        float3 skin=mjSkinFill(base,face,float3(0.,0.,1.),0.,1.,0.,1.,1.);
        return float4(skin,1.);
    }
    if(p.y<192.){
        float3 skin=mjSkinFill(base,float2(1.06,-.465),float3(0.,0.,1.),lane>=4?1.:0.,
                              lane==0?0.:1.,lane==1?1.:0.,.5,lane==2?0.:1.);
        return float4(skin,1.);
    }
    float3 c=lane==0?.12:lane==1?.74:lane==2?.74:lane==3?.74:lane==4?0.:lane==5?1.:.38;
    if(lane<4)return float4(mjPaleFibreFill(c,lane==1?0.:1.,.7,.8,lane==2?.25:1.),1.);
    return float4(mjRoomFill(c),1.);
}
