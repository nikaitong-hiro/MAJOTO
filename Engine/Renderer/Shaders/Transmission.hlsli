#ifndef MAJOTO_TRANSMISSION
#define MAJOTO_TRANSMISSION
#include "ShadowAtlas.hlsli"
Texture2D<float4> mjFrontFilter : register(t8);
Texture2D<float> mjRearDepth : register(t9);
Texture2D<float4> mjRearFilter : register(t10);

// Depth-test first, multiply light through the sheets on each ray, then
// average rays. Interpolating depth or filters before this product causes
// leaks at silhouettes, holes and receivers between two sheets.
float3 mjRayLoss(int2 at,float receiver){
    int3 pixel=int3(at,0);
    float front=mjAtlasDepth.Load(pixel);
    if(receiver<=front)return 0.;
    float3 light=mjFrontFilter.Load(pixel).rgb;
    if(receiver>mjRearDepth.Load(pixel))light*=mjRearFilter.Load(pixel).rgb;
    return 1.-light;
}
float3 mjBilinearLoss(float2 at,float receiver,int2 corner){
    int2 a=int2(floor(at));
    int2 b=min(a+1,corner+1023);
    float2 f=frac(at);
    return lerp(lerp(mjRayLoss(a,receiver),mjRayLoss(int2(b.x,a.y),receiver),f.x),
                lerp(mjRayLoss(int2(a.x,b.y),receiver),mjRayLoss(b,receiver),f.x),f.y);
}
float3 mjFilterCover(float3 world,float3 lamp,uint tile){
    float3 q=mjAtlasProject(world,lamp);
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.||q.z<=0.||q.z>=1.)return 0.;
    int2 corner=int2(tile&1u,(tile>>1u)&1u)*1024;
    float2 centre=corner+511.5+q.xy*float2(512.,-512.);
    float receiver=q.z-.0011;
    // Fixed disk in texel space. No frame seed, dither pattern or screen
    // coordinates, so a stationary light does not shimmer with the camera.
    static const float2 taps[]={
        float2(.17,.06),float2(-.21,.28),float2(.03,-.47),float2(.39,.41),
        float2(-.64,-.09),float2(.63,-.41),float2(-.23,.81),float2(-.44,-.78),
        float2(.91,.31),float2(-.85,.45),float2(.35,-.89),float2(.46,.83)
    };
    float total=0.,weight=0.;
    [unroll]for(uint i=0;i<8;i++){
        int2 at=int2(clamp(centre+.5+14.*taps[i],float2(corner),float2(corner+1023)));
        float gap=max(receiver-mjAtlasDepth.Load(int3(at,0)),0.);
        float w=smoothstep(0.,.0015,gap);
        total+=gap*w;weight+=w;
    }
    float radius=clamp(2.45+235.52*total/max(weight,1.),2.45,16.38);
    float3 loss=0.;
    [loop]for(uint k=0;k<12;++k){
        float2 p=clamp(centre+taps[k]*radius,float2(corner),float2(corner+1023));
        loss+=mjBilinearLoss(p,receiver,corner);
    }
    return loss*((1.-smoothstep(.86,1.,edge))/12.);
}
#endif
