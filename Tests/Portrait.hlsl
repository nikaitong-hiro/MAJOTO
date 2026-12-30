#include "Portrait.hlsli"
#include "Lens.hlsli"
Texture2D<float4> scene:register(t0);
SamplerState linearSampler:register(s0);
Texture2D<float4> backdrop:register(t2);
Texture2D<float4> soft:register(t3);
cbuffer Test : register(b0){float4 settings;}
float4 room(float4 p:SV_Position):SV_Target{
    // Target coordinates in half pixels. A red/blue split with distinct
    // left/right borders and a sharp band at the bottom.
    float r=mjLensRadius(p.y<100.?3.:1.,1.,settings.x);
    return float4(p.x<50.?1.:0.,0.,p.x>=50.?1.:0.,r);
}
float4 subject(float4 p:SV_Position):SV_Target{
    float v=p.x/settings.x;
    float cover=v>=180.&&v<210.?1.:v>=220.&&v<240.?.5:0.;
    return float4(0.,cover,0.,1.-cover);
}
float4 lens(float4 p:SV_Position):SV_Target{
    uint w,h;backdrop.GetDimensions(w,h);
    if(w!=ceil(settings.x*.5)||h!=ceil(settings.y*.5))return float4(1.,1.,1.,1.);
    float4 s=mjSubject(scene,linearSampler,p.xy,settings.z>1.);
    float4 b=mjBackdrop(backdrop,soft,linearSampler,p.xy/settings.xy,settings.y);
    return float4(mjComposite(s,b.rgb),1.);
}

float4 chart(float4 p:SV_Position):SV_Target{
    // Left border, high radiance line, single sharp point against defocus.
    return float4(p.x<4.?1.:0.,uint(p.x)==20?2.:0.,0.,all(int2(p.xy)==int2(20,18))?0.:3.);
}
float4 inspect(float4 p:SV_Position):SV_Target{
    uint w,h;scene.GetDimensions(w,h);
    if(w%2!=0 || h%2!=0)return float4(0.,.5,0.,1.);
    float4 q=mjPortraitResolve(scene,linearSampler,p.xy,1./float2(w,h));
    return float4(q.rgb+float3(0.,0.,q.a/3.),1.);
}
