#ifndef MAJOTO_FIBRE_HLSLI
#define MAJOTO_FIBRE_HLSLI
// An unused or protected vertex still carries its ordinary [0,1] alpha.
float3 mjFibreVertex(float channel){
    uint bits=(uint)max(0.,channel);
    return channel>1.?(float3(bits&255u,(bits>>8)&255u,(bits>>16)&255u)-128.)/127.:0.;
}
// Project the current fibre onto the smooth, two-sided surface. Fading
// across a discontinuity avoids a spark when two opposing tangents cancel.
float3 mjFibreSheen(float3 rgb,float3 n,float3 tangent,float3 L,float3 view,
                    float visibility,float cover,float pale,float pigment,float exposure){
    float3 t=tangent-dot(n,tangent)*n;
    float3 h=L+view;
    float d=dot(t,t),s=dot(h,h);
    t*=rsqrt(max(.00001,d)); h*=rsqrt(max(.00001,s));
    float a=dot(t,h);
    float width=fwidth(a);
    float soft=min(.20,.65*width);
    float reflection=1.-smoothstep(.018,.137+soft,abs(a-.10));
    float bloom=1.-smoothstep(.064,.35+soft,abs(a-.08));
    float bounce=1.-smoothstep(.012,.077+soft,abs(a+.18));
    float resolved=(1.-smoothstep(.10,.47,width))*smoothstep(.05,.59,d)*smoothstep(.01,.19,s);
    float visibilityWeight=(.28+.72*visibility)*(1.-.85*cover)*smoothstep(-.30,.45,dot(n,L));
    float crest=smoothstep(.13,.88,dot(n,h))*smoothstep(.01,.26,dot(n,view));
    float rim=1.-smoothstep(.13,.56,dot(n,view));
    float specular=(.64*reflection+.36*bloom)*crest+.22*rim;
    float3 primary=lerp(float3(.19,.152,.247),float3(.26,.47,.62),pale);
    float3 secondary=lerp(float3(.166,.06,.091),float3(.44,.23,.32),pale);
    float3 lit=rgb+(primary*specular+secondary*bounce*.58*crest)
                     *visibilityWeight*resolved*saturate(exposure)*(1.-saturate(rgb));
    // Cool the shadow side of light-coloured locks without painting over
    // the baked tips, ink and ribbons sharing the same texture.
    lit*=lerp(1.,float3(.958,.978,1.),pale*smoothstep(.05,.70,-dot(n,L)));
    return lerp(rgb,lit,pigment);
}
// Position on the face in half interocular distances. Right/up/forward
// components of light in the head frame. This stylized terminator is
// independent of the small, discontinuous nose and eyelid normals.
float3 mjCheekLight(float3 rgb,float2 xy,float3 lamp,float cover,float pigment,float neck){
    float2 p=clamp(xy,-3.,3.);
    float side=lamp.x;
    float back=saturate(-lamp.z);
    float low=1.-smoothstep(-1.85,-.65,p.y);
    float cheek=1.-smoothstep(.25,1.2,abs(p.y+.56));
    float nose=1.-smoothstep(.035,.36,abs(p.x));
    float bridge=1.-smoothstep(.09,.47,abs(p.y+.57));
    float boundary=.66*side*p.x+.81*lamp.z+.12*lamp.y+.13*cheek-.14*low;
    boundary-=.19*abs(side)*nose*bridge;
    float blur=.155+min(.23,.64*fwidth(boundary));
    float shadow=1.-smoothstep(-blur,blur,boundary);
    float diffuse=1.-smoothstep(-.63,.84,boundary);
    float shade=.47*shadow+.53*diffuse;
    float fringe=smoothstep(.21,.82,cover);
    float3 tint=lerp(1.,float3(.917,.891,.964),shade);
    tint*=lerp(1.,float3(.945,.925,.988),fringe);
    tint*=lerp(1.,float3(.987,.974,.99),low+.10*back);
    float3 painted=rgb*tint;
    // Reduce the chalky bridge. Keep warm reflected colour on cheeks.
    painted*=1.-.009*nose*bridge;
    float warmth=cheek*smoothstep(.42,1.,abs(p.x))*(1.-smoothstep(1.54,2.3,abs(p.x)));
    painted+=warmth*float3(.012,-.009,-.004)*saturate(.9-.46*shade);
    return lerp(rgb,painted,pigment*(1.-saturate(neck)));
}
#endif
