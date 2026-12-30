#ifndef MAJOTO_TOON_HLSLI
#define MAJOTO_TOON_HLSLI
// Linear intensities in, linear intensities out. Unit slope at the knee.
// The channel above the knee retains a positive slope instead of hard clipping.
float3 mjToonShoulder(float3 x,float knee){
    float k=clamp(knee,0.,.99);
    float3 t=max(0.,x-k);
    return min(max(x,0.),k)+(1.-k)*t/((1.-k)+t);
}
// Anti-aliased broad cel band. Widths are half widths in the signal's units.
float mjToonBand(float signal,float center,float softness,float footprint){
    float w=max(.0001,max(softness,.5*abs(footprint)));
    return smoothstep(center-w,center+w,signal);
}
// Screen-space width approximation at grazing normals. Fade under minification
// instead of inking the entire strand or face on a distant mesh.
float mjToonContour(float facing,float gradient,float pixels){
    float g=abs(gradient);
    float w=clamp(g*max(pixels,0.),.0001,.245);
    return (1.-smoothstep(0.,w,abs(facing)))*smoothstep(.0001,.001,w)
         *(1.-smoothstep(.18,.64,g));
}
// Offset a hull in perspective. Keep XY in view-space units so callers may
// choose their own depth convention and vertical field of view.
float2 mjToonExpand(float3 p,float3 normal,float pixelScale){
    float z=max(.0001,p.z);
    float2 axis=normal.xy-p.xy*(normal.z/z);
    return axis*rsqrt(max(.36,dot(axis,axis)))*z*pixelScale;
}
#endif
