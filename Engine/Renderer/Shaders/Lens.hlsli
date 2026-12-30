#ifndef MAJOTO_LENS_HLSLI
#define MAJOTO_LENS_HLSLI
// Colour and background coverage are linear in sample area. Source HDR
// scene must clear to (0,0,0,1). Covered subject samples write RGB,0.
// Apply the SAME kernel to both. In particular do not min-filter alpha.
float4 mjSubject(Texture2D<float4> scene,SamplerState s,float2 p,bool refined) {
    uint w,h;scene.GetDimensions(w,h);
    float2 d=1./float2(w,h);
    if(!refined)return scene.Load(int3(int2(p),0));
    float2 a=clamp((2.*p-.75)*d,.5*d,1.-.5*d);
    float2 b=clamp((2.*p+.75)*d,.5*d,1.-.5*d);
    return .25*(scene.SampleLevel(s,a,0)+scene.SampleLevel(s,b,0)
               +scene.SampleLevel(s,float2(a.x,b.y),0)+scene.SampleLevel(s,float2(b.x,a.y),0));
}
float mjLensRadius(float depth,float focus,float atInfinity){
    return min(48.,atInfinity*abs(1.-focus/max(depth,.001)));
}
float4 mjBackdrop(Texture2D<float4> src,Texture2D<float4> soft,SamplerState s,float2 uv,float height){
    uint w,h;src.GetDimensions(w,h);
    float2 lo=.5/float2(w,h),hi=1.-lo;
    float4 centre=src.SampleLevel(s,clamp(uv,lo,hi),0);
    float r=clamp(centre.a,0.,48.);
    if(r*height<450.)return centre;
    float2 delta=float2(float(h)/float(w),1.)*(r/900.);
    // Stable, area-uniform aperture samples. Attenuate the outer ring
    // smoothly. In-focus room details should not spill onto a distant wall.
    uint cw,ch;soft.GetDimensions(cw,ch);
    float2 minUv=.5/float2(cw,ch),maxUv=1.-minUv;
    float blend=smoothstep(11.,30.,r*height/900.);
    float3 rgb=lerp(centre.rgb,soft.SampleLevel(s,clamp(uv,minUv,maxUv),0).rgb,blend);
    float total=1.;
    [unroll] for(uint k=0;k<48;++k){
        float t=(k+.5)/48.;
        float phi=k*2.39996323;
        float2 tap=uv+float2(cos(phi),sin(phi))*sqrt(t)*delta;
        float4 a=0.,b=0.;
        [branch] if(blend<1.)a=src.SampleLevel(s,clamp(tap,lo,hi),0);
        [branch] if(blend>0.)b=soft.SampleLevel(s,clamp(tap,minUv,maxUv),0);
        float4 q=lerp(a,b,blend);
        float edge=smoothstep(.0,.36,q.a/max(r,.01)-sqrt(t)*.32);
        float weight=(1.-.48*t)*edge;
        rgb+=q.rgb*weight;
        total+=weight;
    }
    return float4(lerp(centre.rgb,rgb/total,smoothstep(.5,1.5,r*height/900.)),r);
}
float3 mjComposite(float4 subject,float3 room){
    return subject.rgb+saturate(subject.a)*room;
}
#endif
