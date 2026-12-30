#include "Fibre.hlsli"
float4 psMain(float4 p:SV_POSITION):SV_TARGET{
    float x=frac(p.x/128.)*4.-2.;
    int panel=(int)floor(p.x/128.);
    float3 key=float3(.85,0,.5267827);
    if(p.y<128.){
        if(panel==1)key.x*=-1.;
        float3 c=mjCheekLight(.96,float2(x,-.5),key,0.,panel==2?0.:1.,panel==3?1.:0.);
        return float4(c,1.);
    }
    float3 tangent=mjFibreVertex(panel==0?8454016.:panel==1?8421631.:0.);
    float3 c=mjFibreSheen(.12,float3(0,0,1),tangent,panel==3?float3(0,0,-1):key,
                           float3(0,0,1),1.,0.,0.,1.,1.);
    return float4(c,1.);
}
