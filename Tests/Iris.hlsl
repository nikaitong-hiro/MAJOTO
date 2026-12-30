#include "Iris.hlsli"
cbuffer Test:register(b0){float4 settings;}
float4 psMain(float4 p:SV_POSITION):SV_TARGET{
    // Four light directions. Last two rows test a closed lid and a distant iris.
    float x=floor(p.x/128.);
    float y=floor(p.y/128.);
    float2 coord=frac(p.xy/128.)*2.-1.;
    float3 decoded=mjIrisVertex(y==1.?-262144.:-16777216.);
    float4 l=mjIrisLobes(float3(coord,decoded.z),float2(-.75+.5*x,.45),0.,
                          y==2.?.4:2./128.,1.);
    if(settings.x>0.)
        l=mjPaintedIrisLobes(float3(coord,decoded.z),float2(-.75+.5*x,.45),0.,
                             y==2.?.4:2./128.,1.);
    float3 base=float3(.50,.25,.75);
    if(y==3.){
        float3 tone=float3(.095,.068,.13);
        float3 v=float3(0,0,1);
        float3 n=normalize(float3(coord.x,0,1));
        return float4(mjHairLight(tone,n,x==2.?v:float3(0,1,0),
            x==1.?-v:v,v,1.,0.,0.,x==3.?0.:1.,1.),1.);
    }
    return float4(mjIrisColor(base,l),l.w);
}
