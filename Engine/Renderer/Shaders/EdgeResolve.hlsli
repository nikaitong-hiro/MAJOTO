// Native-size world resolve. Input is already MSAA resolved in display RGB.
// Alpha can contain scene depth. Never alter it or sample across a wrap seam.
#ifndef MJ_EDGE_RESOLVE
#define MJ_EDGE_RESOLVE
float3 mjResolveEdge(Texture2D<float4> source,SamplerState bilinear,
                     float2 uv,float2 texel,float3 center){
    float2 lo=.5*texel,hi=1.-lo;
    float2 d=.36*texel;
    float2 r=float2(d.x,-d.y);
    float3 a=source.SampleLevel(bilinear,clamp(uv+d,lo,hi),0).rgb;
    float3 b=source.SampleLevel(bilinear,clamp(uv-d,lo,hi),0).rgb;
    float3 c=source.SampleLevel(bilinear,clamp(uv+r,lo,hi),0).rgb;
    float3 e=source.SampleLevel(bilinear,clamp(uv-r,lo,hi),0).rgb;
    // A narrow separable tent redistributes the discrete steps at silhouette
    // crossings. Leave locally smooth shading, grain and distant haze alone.
    float3 filtered=(a+b+c+e)*.25;
    // Keep residuals smaller than a display code value. A hard contrast
    // gate can itself flicker when the last sub-sample enters a thin light.
    return filtered+clamp(center-filtered,-1./255.,1./255.);
}
#endif
