#ifndef MAJOTO_IRIS_HLSLI
#define MAJOTO_IRIS_HLSLI
// Decode once per vertex before perspective interpolation. Nonnegative
// channels belong to other parts of the same cutout material.
float3 mjIrisVertex(float channel){
    if(channel>=0.)return 0.;
    uint k=(uint)(-channel)-1;
    return float3(float2(k&511u,(k>>9)&511u)*(2./511.)-1.,(k>>18)/63.);
}
float mjEyeSpot(float2 p,float radius,float footprint){
    float w=max(.006,.58*footprint);
    return (1.-smoothstep(radius-w,radius+w,length(p)))*saturate(radius/w);
}
// Return a pigment multiplier, two reflection weights and a blend factor.
// Inputs are in a moving head frame, independent of UV seams and mirroring.
float4 mjIrisLobes(float3 iris,float2 key,float2 view,float footprint,float light){
    float2 p=iris.xy;
    float2 shift=clamp(.30*key+.18*view,-.37,.37);
    float2 centre=float2(.23,.19)+shift;
    float rim=1.-smoothstep(.69,.97,length(p));
    float fade=smoothstep(.05,.72,iris.z)*(1.-smoothstep(.10,.32,footprint))*rim;
    float glint=mjEyeSpot(p-centre,.092,footprint);
    float broad=mjEyeSpot((p-centre)*float2(.84,1.1),.22,footprint);
    float2 q=p-float2(-.32,-.42)+shift*.48;
    float secondary=mjEyeSpot(q*float2(.72,1.18),.075,footprint);
    float shade=smoothstep(-.28,.58,p.y-.19*shift.x*p.x);
    float pool=smoothstep(.10,.61,-p.y)*rim;
    return float4(1.-.21*shade+.16*pool*light,
                  (.77*glint+.105*broad)*light,(.47*secondary+.18*pool)*light,fade);
}
// Some models supply their own catchlight polygons. Keep their single
// sharp reflection and move a broad, dim panel across the underlying iris.
// The last component is the same blink and minification gate as the default.
float4 mjPaintedIrisLobes(float3 iris,float2 key,float2 view,float footprint,float light){
    float2 p=iris.xy;
    float2 shift=clamp(.30*key+.18*view,-.37,.37);
    float2 d=(p-float2(.23,.19)-shift)*float2(.8,1.7);
    float field=exp2(-6.*dot(d,d));
    float rim=1.-smoothstep(.69,.97,length(p));
    float fade=smoothstep(.05,.72,iris.z)*(1.-smoothstep(.10,.32,footprint))*rim;
    float shade=smoothstep(-.28,.58,p.y-.19*shift.x*p.x);
    float pool=smoothstep(.10,.61,-p.y)*rim;
    return float4(1.-.075*shade+.087*pool*light,.135*field*light,.097*pool*light,fade);
}
float3 mjIrisColor(float3 rgb,float4 lobes){
    float3 pigment=rgb*lobes.x;
    pigment+=float3(.62,.76,1.)*lobes.z*(1.-saturate(pigment));
    return lerp(rgb,lerp(pigment,float3(1.,.997,.99),lobes.y),lobes.w);
}
// Low-frequency head-space shadow for drawn faces. The key follows the
// character as it turns. Keep albedo lines independent of this transfer.
float3 mjFaceFill(float3 rgb,float2 sideLight,float backlight,float cover,float pigment){
    float shade=smoothstep(.05,.87,sideLight.x*sideLight.y+backlight*.28);
    float occluded=smoothstep(.26,.85,cover);
    float3 cool=float3(.978,.978,1.01);
    float3 fill=lerp(float3(1.003,1.007,1.012),cool,shade);
    fill*=lerp(1.,float3(.942,.929,.975),occluded*.82);
    return lerp(rgb,rgb*fill,pigment);
}
// A soft secondary fibre reflection. Project the animated head-up vector
// onto the surface instead of anchoring the band to world vertical.
float3 mjHairLight(float3 rgb,float3 n,float3 up,float3 L,float3 v,
                  float visibility,float veil,float pale,float pigment,float exposure){
    float3 H=L+v;
    float strength=dot(H,H);
    H*=rsqrt(max(.0001,strength));
    float3 t=up-dot(up,n)*n;
    float t2=dot(t,t);
    float phase=dot(t,H)*rsqrt(max(.0001,t2));
    float footprint=fwidth(phase);
    float width=.13+min(.16,.56*footprint);
    float core=1.-smoothstep(.016,width,abs(phase-.11));
    float scatter=1.-smoothstep(.05,width+.19,abs(phase-.07));
    float band=(.52*core+.48*scatter)*(1.-smoothstep(.12,.54,footprint));
    float edge=1.-smoothstep(.18,.58,saturate(dot(n,v)));
    float lobes=(band*smoothstep(.28,.94,dot(n,H))+.41*edge)
               *smoothstep(-.28,.47,dot(n,L))*smoothstep(.04,.37,t2);
    lobes*=smoothstep(.01,.12,strength)*(.32+.68*visibility)*(1.-.79*veil);
    float3 lightColor=lerp(float3(.138,.115,.181),float3(.16,.33,.49),pale);
    float3 lit=rgb+lightColor*lobes*(1.-saturate(rgb))*saturate(exposure);
    float cold=smoothstep(.12,.79,-dot(n,L));
    lit*=lerp(1.,float3(.952,.978,1.005),pale*cold);
    return lerp(rgb,lit,pigment);
}
#endif
