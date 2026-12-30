#ifndef MAJOTO_LOCAL_SHADOW
#define MAJOTO_LOCAL_SHADOW
cbuffer LocalShadowFrame : register(b1){float3 mjShadowOrigin;};
Texture2D<float> mjBlockers : register(t6);

// Metres. Local projection spans 1.2 m and covers 2 m along the light.
// Use the very same projection in the masked caster and receiver passes.
float3 mjLocalProject(float3 world,float3 toLight){
    float3 z=-normalize(toLight);
    float3 x=normalize(cross(abs(z.y)<.99?float3(0,1,0):float3(1,0,0),z));
    float3 y=cross(z,x);
    float3 p=world-mjShadowOrigin;
    return float3(dot(p,x)/.6,dot(p,y)/.6,.5+dot(p,z)*.5);
}

// Estimate blocker distance before widening the filter. The spiral stays
// fixed in light space, including during camera motion and replay.
float mjLocalCover(SamplerComparisonState cmp,float3 world,float3 toLight,float lightRadius){
    float3 proj=mjLocalProject(world,toLight);
    float edge=max(abs(proj.x),abs(proj.y));
    if(edge>=1.||proj.z<=0.||proj.z>=1.)return 0.;
    float2 uv=proj.xy*float2(.5,-.5)+.5;
    float receiver=proj.z-.0009;
    static const float2 disk[]={
       float2(0.12076,0.00000),
       float2(-0.17488,0.16021),
       float2(0.02736,-0.31172),
       float2(0.22732,0.29650),
       float2(-0.41923,-0.07416),
       float2(0.39837,-0.25341),
       float2(-0.13353,0.49674),
       float2(-0.25507,-0.49111),
       float2(0.55405,0.20234),
       float2(-0.57695,0.23815),
       float2(0.27834,-0.59479),
       float2(0.20581,0.65617),
       float2(-0.62065,-0.35968),
       float2(0.72843,-0.16014),
       float2(-0.44472,0.63257),
       float2(-0.10278,-0.79311),
       float2(0.63112,0.53191),
       float2(-0.84952,0.03513),
       float2(0.61980,-0.61679),
       float2(-0.04148,0.89696),
       float2(-0.58998,-0.70699),
       float2(0.93475,0.12577),
       float2(-0.79214,0.55115),
       float2(0.21649,-0.96231)
    };
    float sum=0,weight=0;
    [unroll]for(int i=0;i<9;i++){
        float2 d=i?disk[(i*7)%24]*.010:0.;
        float z=mjBlockers.Load(int3(clamp(int2((uv+d)*2048.),0,2047),0));
        float blocked=z<receiver?1.:0.;
        sum+=blocked*(receiver-z);weight+=blocked;
    }
    float separation=sum*2./max(weight,1.);
    float radius=clamp(.0008+separation*lightRadius/1.2,.0008,.013);
    float visible=0;
    [unroll]for(int j=0;j<24;j++)
        visible+=mjBlockers.SampleCmpLevelZero(cmp,uv+disk[j]*radius,receiver);
    return saturate(1.-visible*(1./24.))*(1.-smoothstep(.9,1.,edge));
}
#endif
