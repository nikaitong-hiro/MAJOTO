#ifndef MAJOTO_CHARACTER_LIGHT
#define MAJOTO_CHARACTER_LIGHT
#include "ShadowAtlas.hlsli"
#ifdef MAJOTO_FILTER_LIGHT
#include "Transmission.hlsli"
typedef float3 MJLightLoss;
#else
typedef float MJLightLoss;
#endif
MJLightLoss mjActorLoss(SamplerComparisonState cmp,float3 world,float3 lamp,uint tile){
#ifdef MAJOTO_FILTER_LIGHT
    return mjFilterCover(world,lamp,tile);
#else
    return mjAtlasCover(cmp,world,lamp,tile);
#endif
}
// Display-space finishing for painted characters. The geometric normal is
// intentionally absent from the face response. Small lid/nose triangles
// must not split the light band or turn the centre of the face grey.
float3 mjSkinRelief(float3 rgb,float2 face,float3 lamp,MJLightLoss shade,float pigment,float neck,
                    float exposure,float studio){
    float2 p=clamp(face,float2(-2.4,-2.4),float2(2.4,1.7));
    float3 head=normalize(float3(.47*p.x,.42*(p.y+.46),1.));
    float nl=dot(head,lamp);
    float band=1.-smoothstep(-.08,.78,nl);
    float under=1.-smoothstep(-1.91,-.96,p.y);
    float bridge=exp2(-dot(p*float2(3.,1.)+float2(0,.49),p*float2(3.,1.)+float2(0,.49)));
    float warmth=1.-studio*.64;
    float3 penumbra=lerp(float3(.116,.156,.092),float3(.078,.116,.055),studio);
    float3 skin=rgb*(1.-shade*penumbra);
    skin*=1.-warmth*(float3(.061,.093,.069)*band+float3(.041,.059,.047)*under);
    skin+=min(max(0.,1.-skin),.15)*float3(.084,.054,.025)*bridge*
          saturate(lamp.z)*(1.-shade);
    float guard=saturate(pigment)*smoothstep(.20,.86,rgb.r)*saturate(exposure);
    guard*=1.-.77*saturate(neck);
    return lerp(rgb,skin,guard);
}
float3 mjStrandRelief(float3 rgb,float3 normal,float3 lightDir,float visibility,
                      float pale,float cover,float exposure,float studio){
    float nl=dot(normal,lightDir);
    float soft=.64*(1.-smoothstep(-.42,.7,nl))+.36*(1.-saturate(visibility));
    float cool=(soft+.45*cover)*(1.-.57*studio);
#ifdef MAJOTO_FILTER_LIGHT
    // Keep the gentle front-lit studio fill on pale locks.
    cool*=1.-.46*studio*smoothstep(.08,.72,nl);
#endif
    // Keep the blue channel high in occluded white locks. Leave dyed ends,
    // outlines and ornaments on the atlas untouched.
    float weight=pale*smoothstep(.31,.86,min(rgb.g,rgb.b))*saturate(exposure);
    return rgb*(1.-float3(.139,.089,.027)*saturate(cool)*weight);
}
float3 mjFabricRelief(float3 rgb,float3 n,float3 lamp,float visibility,MJLightLoss cover){
    float nl=dot(n,lamp);
    float width=min(.2,.64*fwidth(nl));
    float matte=1.-smoothstep(-.34-width,.42+width,nl)*(.25+.75*visibility);
    float3 tint=float3(.117,.131,.092)*matte+float3(.159,.175,.125)*cover;
    float pale=smoothstep(.38,.84,min(rgb.r,min(rgb.g,rgb.b)));
    return rgb*(1.-tint*(.48+.52*pale));
}
#ifdef MAJOTO_FILTER_LIGHT
// The viewer-facing fibre edge scatters grazing and back light. A lock in
// front of this one attenuates the rim in the same colour as its cast shadow.
// Only the illuminated side opens up, even on a two-sided card.
float3 mjFibreScatter(float3 rgb,float3 dye,float3 world,float3 n,float3 v,
                      float3 lamp,uint tile,float energy){
    float nl=dot(n,lamp),nv=dot(v,n),lv=dot(lamp,v);
    float grazing=1.-smoothstep(.09,.81,abs(nv));
    float side=(nv<0.?-1.:1.)*(nl-lv*nv);
    float forward=1.-smoothstep(-.78,.51,lv);
    float rim=smoothstep(-.26,.66,side)*(.24+.76*grazing);
    float strength=forward*rim*saturate(energy);
    if(strength<.0005)return rgb;
    float3 q=mjAtlasProject(world,lamp);
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.||q.z<=0.||q.z>=1.)return rgb;
    int2 corner=int2(tile&1u,(tile>>1u)&1u)*1024;
    float2 centre=corner+511.5+q.xy*float2(512.,-512.);
    float3 incident=1.;
    static const float2 offsets[]={float2(-2,-1),float2(1,-2),float2(2,1),float2(-1,2)};
    [unroll]for(uint k=0;k<4;k++){
        float2 at=clamp(centre+offsets[k],float2(corner),float2(corner+1023));
        incident-=.25*mjBilinearLoss(at,q.z-.002,corner);
    }
    float3 tint=lerp(float3(.72,.58,.84),dye,.64);
    float3 reserve=min(.42,max(0.,1.-rgb));
    return rgb+reserve*tint*incident*strength*(1.-smoothstep(.86,1.,edge))*.94;
}
#endif
// Separate painted eyes and face textures need no toon remapping.
float3 mjAtlasTint(SamplerComparisonState cmp,float3 world,float3 lamp,uint tile,float3 camera,uint surface){
    float visibility=1.-smoothstep(5.,9.,length(camera-mjShadowOrigin));
    MJLightLoss shade=mjActorLoss(cmp,world,lamp,tile)*visibility;
    return 1.-shade*(surface==3u?float3(.063,.072,.045):float3(.103,.134,.082));
}
#endif
