#define MAJOTO_FILTER_CASTER
#include "AtlasCaster.hlsl"

// Two passes share the projection, coverage and raster depth bias. On the
// second pass t7 is the read-only depth of the first, never the active DSV.
float4 psMain(Point i):SV_TARGET{
    float2 uv=options.w>.5?clamp(i.uv,.001,.999):i.uv;
    float4 paint=atlasMask.Sample(wrapSampler,uv);
    if(paint.a<.5/255.)discard;
    if(options.x>.5){
        float first=mjAtlasDepth.Load(int3(int2(i.p.xy),0));
        // Merge coincident front/back copies of the same card (0.25 mm).
        if(i.p.z<=first+.00025/1.28)discard;
    }
    // Generic filters supply linear RGB transmittance. Painted hair cards
    // use a bounded dye estimate, so white tips still cast a visible shadow.
    float3 transmission=paint.rgb;
    if(options.y>.5){
        float3 pigment=saturate(paint.rgb);
        float3 dye=pigment*lerp(.55,1.,pigment);
        transmission=float3(.065,.048,.077)+dye*float3(.44,.39,.48);
    }
    float3 through=lerp(1.,transmission,paint.a);
    // A fully clear colour filter must not consume a peel slot.
    if(all(through>1.-.5/255.))discard;
    return float4(through,1.);
}
