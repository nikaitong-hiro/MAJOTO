#ifndef MAJOTO_SAMPLE_LENS_HLSLI
#define MAJOTO_SAMPLE_LENS_HLSLI
// Reconstruct one pixel from a 2x per-axis HDR target. A box resolve first
// would discard the position of a hair or eyelash inside each source pixel.
// The legacy profile uses six rows and columns per MSAA lattice.
float mjSampleWeight(float x){
    // A compact, nonnegative kernel with zero derivative at either end.
    // Avoid adding a hard outer ring when a strand crosses a pixel boundary.
    float w=saturate(1.-x*x/9.);
    return w*w*(2.-w);
}
// Four output-pixel taps on each of the two interleaved source grids.
// Constant zeroth, first and second moments keep the brightness, position
// and spread of a moving line independent of the phase of the sample grid.
float mjOpticalWeight(float x,float v){
    float t=abs(x)*.5;
    float u=max(0.,2.-t);
    float outer=u*u*((1.5*v-.5)+(.5-v)*u);
    float inner=1.-v+t*t*((4.5*v-2.5)+(1.5-3.*v)*t);
    return t<1.?inner:outer;
}
// Both profiles have the same radius and run on identical input taps.
// Slightly more spread reduces temporal reversals on moving line art.
float mjStableWeight(float x){return mjOpticalWeight(x,.46);}
// Millimetres covered by one output pixel on the plane of focus.
// The head is resolved at the small end. A more distant silhouette
// has narrower lines, so spread their energy a little farther.
float mjPortraitVariance(float mm){
    return mm>0. ? .484+.032*smoothstep(.25,.75,mm) : .46;
}
// The radius must be a compile-time constant. Both branches use the
// actual MSAA sample offsets and clamp only the final texture coordinates.
float4 mjReconstructSubject(Texture2DMS<float4> scene,float2 p,bool stable,float pitchMm){
    float variance=mjPortraitVariance(pitchMm);
    int radius=stable?4:3;
    int taps=radius*2;
    uint w,h,count;
    scene.GetDimensions(w,h,count);
    int2 first=int2(p)*2+1-radius;
    int2 hi=int2(w,h)-1;
    float4 sum=0.;
    float total=0.;
    [loop] for(uint k=0;k<count;++k){
        float2 offset=scene.GetSamplePosition(k);
        float wx[8],wy[8];
        float2 norm=0.;
        [unroll] for(int j=0;j<taps;++j){
            float2 d=(j-radius+.5)+offset;
            wx[j]=stable?mjOpticalWeight(d.x,variance):mjSampleWeight(d.x);
            wy[j]=stable?mjOpticalWeight(d.y,variance):mjSampleWeight(d.y);
            norm+=float2(wx[j],wy[j]);
        }
        total+=norm.x*norm.y;
        [unroll] for(int y=0;y<taps;++y){
            float4 row=0.;
            [unroll] for(int x=0;x<taps;++x){
                int2 q=clamp(first+int2(x,y),0,hi);
                row+=wx[x]*scene.Load(q,k);
            }
            sum+=wy[y]*row;
        }
    }
    // Coverage and colour must use identical weights, including at borders.
    return sum/total;
}
// Preserve the original explicit reconstruction entry point for other clients.
float4 mjReconstructSubject(Texture2DMS<float4> scene,float2 p,bool stable){
    return mjReconstructSubject(scene,p,stable,0.);
}
float4 mjSampleSubject(Texture2DMS<float4> scene,float2 p){
    return mjReconstructSubject(scene,p,false,0.);
}
float4 mjStableSubject(Texture2DMS<float4> scene,float2 p){
    return mjReconstructSubject(scene,p,true,0.);
}
float4 mjPortraitSubject(Texture2DMS<float4> scene,float2 p,float pitchMm){
    return mjReconstructSubject(scene,p,true,pitchMm);
}
#endif
