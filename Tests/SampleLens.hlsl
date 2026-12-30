#include "SampleLens.hlsli"
cbuffer Test : register(b0){float4 settings;}
Texture2DMS<float4> subject:register(t0);
Texture2D<float4> room:register(t2);
Texture2D<float4> soft:register(t3);

// Same conventional resolve for all sample indices. In the custom resolve a
// moving subpixel stripe must redistribute energy between adjacent output pixels.
float4 pattern(float4 p:SV_Position,uint id:SV_SampleIndex):SV_Target{
    bool edge=p.x<8. || p.x>=settings.y*2.-8.;
    float stripe=uint(p.x)==200 && id==(uint)settings.x ? 1. : 0.;
    return float4(stripe,edge?1.:0.,0.,1.-stripe);
}
float4 readSamples(float4 p:SV_Position):SV_Target{
    float4 s=mjSampleSubject(subject,p.xy);
    float3 bg=room.Load(int3(1,1,0)).rgb;
    float3 blurred=soft.Load(int3(0,0,0)).rgb;
    return float4(s.r,s.g,s.a*(bg.r+blurred.r)*.5,1.);
}

float4 readStable(float4 p:SV_Position):SV_Target{
    float4 s=mjStableSubject(subject,p.xy);
    float3 bg=room.Load(int3(1,1,0)).rgb;
    float3 blurred=soft.Load(int3(0,0,0)).rgb;
    // Probe one source sublattice at 257 phases, including both joins.
    // No geometry touches the green channel in these interior columns.
    uint x=uint(p.x);
    if(x>=128 && x<=384){
        float phase=(x-128)/256.;
        float3 moments=0.;
        bool bad=false;
        [unroll]for(int i=-1;i<=2;++i){
            float u=i-phase;
            float w=mjStableWeight(2.*u);
            moments+=w*float3(1.,u,u*u);
            bad=bad||!(w>=0.);
        }
        if(bad||!all(abs(moments-float3(1,0,.46))<.000003))s.g=1.;
        // Check both clamps and the centre of the continuous transition.
        [unroll]for(int mode=0;mode<4;mode++){
            float pitch=mode==0?0.:mode==1?.12:mode==2?.5:1.2;
            float v=mjPortraitVariance(pitch);
            float target=mode==0?.46:mode==1?.484:mode==2?.500:.516;
            moments=0.;
            [unroll]for(int j=-1;j<=2;++j){
                float u=j-phase;
                float w=mjOpticalWeight(2.*u,v);
                moments+=w*float3(1.,u,u*u);
                if(!(w>=0.))s.g=1.;
            }
            if(!all(abs(moments-float3(1,0,target))<.000003))s.g=1.;
        }
    }
    return float4(s.r,s.g,s.a*(bg.r+blurred.r)*.5,1.);
}
