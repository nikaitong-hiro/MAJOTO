#include "Frame.hlsli"
#include "Solar.hlsli"
float skyCloudField(float3 d) {
    float2 p=d.xz/max(.05,saturate(d.y)+.03)*1.45;
    return .6*noise(p)+.26*noise(p*2.6)+.14*noise(p*6);
}
struct VOut { float4 pos:SV_Position; float3 ray:TEXCOORD; };
VOut vsMain(uint id : SV_VertexID) {
    float2 ndc=float2(id==1?3:-1,id==2?3:-1);
    VOut v;
    v.pos=float4(ndc,1,1);
    v.ray=mul(model,float4(ndc,1,0)).xyz;
    return v;
}
float4 psMain(VOut v) : SV_Target0 {
    float3 dir=normalize(v.ray);
    if(options.x==8 || options.x==9){
        float rim=pow(saturate(1-abs(dir.y+.25)),2.);
        float3 bg=options.x==9 ? lerp(float3(.013,.027,.049),float3(.20,.285,.363),rim)
                             : lerp(float3(.0009,.002,.005),float3(.006,.018,.031),rim);
        return float4(bg,1);
    }
    if(options.x==3) dir.y=-dir.y;
    float h=saturate(dir.y);
    float sunCos=saturate(dot(dir,light.xyz));
    float3 sky=lerp(float3(.99,.9,.76),float3(.23,.57,.8),smoothstep(0,.56,h));
    float f=skyCloudField(dir);
    sky=lerp(sky,float3(1,.94,.83),smoothstep(.49,.68,f)*smoothstep(.02,.22,h)*.86);
    sky+=float3(.48,.32,.11)*pow(sunCos,14);
    float radius=length(dir-light.xyz);
    [branch]if(radius<.075){
        float column=smoothstep(.49,.74,skyCloudField(light.xyz))*smoothstep(.02,.22,light.y);
        sky+=.7*mjSolarBeam(light.y,column,0.)*mjSolarProfile(radius);
    }
    if(options.w==2) sky=lerp(sky,float3(.56,.66,.73),.71);
    if(options.w==1) sky+=float3(.8,.45,.12)*pow(sunCos,5);
    return float4(pow(abs(sky),2.2),1);
}
