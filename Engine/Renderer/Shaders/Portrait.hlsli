#ifndef MAJOTO_PORTRAIT_HLSLI
#define MAJOTO_PORTRAIT_HLSLI
// Source is a 2x HDR scene, with circle of confusion in alpha. Position is
// the centre of a destination pixel in native pixel coordinates.
float4 mjPortraitResolve(Texture2D<float4> src, SamplerState linearSampler,
                         float2 position, float2 texel) {
    float2 uv=position*2.*texel;
    float2 lo=.5*texel, hi=1.-lo;
    // Four bilinear taps form a separable [1 3 3 1]/8 reconstruction.
    float2 a=clamp(uv-.75*texel,lo,hi), b=clamp(uv+.75*texel,lo,hi);
    float3 colour=(src.SampleLevel(linearSampler,a,0).rgb
                  +src.SampleLevel(linearSampler,float2(b.x,a.y),0).rgb
                  +src.SampleLevel(linearSampler,float2(a.x,b.y),0).rgb
                  +src.SampleLevel(linearSampler,b,0).rgb)*.25;
    // Keep the nearest sharp subject in the central 2x2 footprint. The wider
    // colour kernel must not let an out-of-focus background defocus a strand.
    float4 coc=src.GatherAlpha(linearSampler,uv);
    return float4(colour,min(min(coc.x,coc.y),min(coc.z,coc.w)));
}
#endif
