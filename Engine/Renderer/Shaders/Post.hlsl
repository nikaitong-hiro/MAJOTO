#include "Frame.hlsli"
Texture2D scene : register(t0);
SamplerState linearWrap : register(s0);
struct VOut {float4 p:SV_Position;float2 uv:TEXCOORD;};
VOut vsMain(uint id:SV_VertexID){
    VOut o;
    o.uv=float2(id==1?2:0,id==2?2:0);
    o.p=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
    return o;
}
float3 sampleHDR(float2 uv,float2 dx){
    return scene.SampleLevel(linearWrap,clamp(uv,.5*dx,1-.5*dx),0).rgb;
}
float luma(float3 v){return dot(v,float3(.2126,.7152,.0722));}
float4 psMain(VOut i):SV_Target0{
    uint w,h;scene.GetDimensions(w,h);
    float2 d=1./float2(w,h);
    float3 c=sampleHDR(i.uv,d);
    if(options.x>0){
        float3 a=sampleHDR(i.uv+float2(d.x,0),d),b=sampleHDR(i.uv-float2(d.x,0),d);
        float3 e=sampleHDR(i.uv+float2(0,d.y),d),f=sampleHDR(i.uv-float2(0,d.y),d);
        float2 gradient=float2(luma(a-b),luma(e-f));
        float strength=length(gradient);
        float2 t=float2(-gradient.y,gradient.x)*d/max(strength,.001);
        float3 across=(a+b+e+f)*.25;
        float3 along=(sampleHDR(i.uv+t*.65,d)+sampleHDR(i.uv-t*.65,d))*.5;
        c=lerp(c,lerp(along,across,.31),smoothstep(.055,.29,strength)*.72);
    }
    float3 x=max(0,c*light.w);
    float3 mapped=saturate((x*(2.51*x+.03))/(x*(2.43*x+.59)+.14));
    return float4(pow(mapped,1./2.2),1);
}
