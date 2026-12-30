#ifndef MAJOTO_SHADOW_ATLAS
#define MAJOTO_SHADOW_ATLAS
#include "LocalShadow.hlsli"
Texture2D<float> mjAtlasDepth : register(t7);

// A tile covers 64 cm in x/y and 128 cm along the light. Parallel
// transport +X from the zenith so the projection does not spin overhead.
float3 mjAtlasProject(float3 world,float3 lamp){
    float3 l=lamp*rsqrt(max(1.e-10,dot(lamp,lamp)));
    float3 x=l.y>-.99?float3(1,0,0)-l.x*(l+float3(0,1,0))/max(.01,1.+l.y)
                       :normalize(cross(float3(0,0,1),l));
    float3 p=world-mjShadowOrigin;
    return float3(dot(p,x)/.32,dot(p,cross(x,l))/.32,.5-dot(p,l)/1.28);
}
float2 mjAtlasCentre(uint tile){
    return .25+.5*float2(tile&1u,(tile>>1u)&1u);
}
float mjAtlasCover(SamplerComparisonState cmp,float3 world,float3 lamp,uint tile){
    float3 q=mjAtlasProject(world,lamp);
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.||q.z<=0.||q.z>=1.)return 0.;
    float2 centre=mjAtlasCentre(tile);
    float2 uv=centre+q.xy*float2(.25,-.25);
    // Every bilinear footprint must stay inside this tile, even if a
    // neighbouring projector uses a completely different coordinate frame.
    float2 lo=centre-.25+.5/2048.,hi=centre+.25-.5/2048.;
    float receiver=q.z-.0011;
    static const float2 taps[]={
        float2(.13,0.),float2(-.22,.21),float2(.04,-.40),float2(.29,.37),
        float2(-.52,-.09),float2(.49,-.32),float2(-.16,.62),float2(-.32,-.61),
        float2(.68,.25),float2(-.72,.30),float2(.34,-.73),float2(.25,.82),
        float2(-.78,-.45),float2(.91,-.21),float2(-.54,.79),float2(-.13,-.97)
    };
    float sum=0.,weight=0.;
    [unroll]for(uint k=0;k<8;k++){
        float2 at=clamp(uv+taps[k]*.006,lo,hi);
        float gap=max(receiver-mjAtlasDepth.Load(int3(int2(at*2048.),0)),0.);
        float w=smoothstep(.0,.0015,gap);
        sum+=w*gap;weight+=w;
    }
    float radius=clamp(.0012+.115*sum/max(1.,weight),.0012,.008);
    float light=0.;
    [unroll]for(uint j=0;j<16;j++)
        light+=mjAtlasDepth.SampleCmpLevelZero(cmp,clamp(uv+taps[j]*radius,lo,hi),receiver);
    return saturate(1.-light/16.)*(1.-smoothstep(.86,1.,edge));
}
#endif
