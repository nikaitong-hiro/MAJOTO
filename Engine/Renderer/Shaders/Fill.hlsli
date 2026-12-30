#ifndef MAJOTO_FILL_HLSLI
#define MAJOTO_FILL_HLSLI
// Display-referred RGB in the toon pass. Position is relative to the midpoint
// of the eyes, in half interocular distances. All colour masks are continuous.
float mjMalarMask(float2 position){
    float2 q=(float2(abs(position.x),position.y)-float2(1.06,-.465))/float2(.41,.255);
    return exp2(-1.52*dot(q,q));
}
float3 mjSkinFill(float3 rgb,float2 position,float3 lamp,float cover,
                  float pigment,float neck,float rose,float exposure){
    float protectedMask=saturate(pigment)*(1.-saturate(neck));
    float neutral=smoothstep(.34,.83,min(rgb.g,rgb.b));
    float shade=smoothstep(.13,.84,cover);
    float sky=saturate(.57+.16*lamp.y+.27*lamp.z);
    float3 fill=(1.-saturate(rgb))*float3(.34,.33,.19)*shade*sky;
    float facing=saturate(.7+.25*lamp.x*clamp(position.x,-1.,1.)+.14*lamp.z);
    float warmth=mjMalarMask(position)*(.76+.24*facing)*(.90+.1*rose);
    // Return some warm light under the eyes without bleaching the mouth,
    // painting the nose or darkening the neck. Keep the value below white.
    float3 blush=float3(.08*(1.-saturate(rgb.r)),-.048*rgb.g,-.037*rgb.b)*warmth;
    return saturate(rgb+(fill+blush)*(neutral*protectedMask*saturate(exposure)));
}
float3 mjPaleFibreFill(float3 rgb,float pale,float facing,float cover,float exposure){
    // Light through pale strands is broad. Keep the line art and coloured tips.
    float colour=min(rgb.r,min(rgb.g,rgb.b));
    float mask=saturate(pale)*smoothstep(.46,.79,colour);
    float coverage=.79+.21*saturate(cover);
    float wrap=.80+.20*saturate(facing);
    float3 sky=float3(.985,.997,1.)*min(1.,sqrt(max(exposure,0.)));
    return saturate(rgb+max(0.,sky-rgb)*float3(.66,.61,.49)*mask*coverage*wrap);
}
// Soft room bounce operates on the background term in the lens composite.
// Fade at the ends of the ramp so black ink and bright lights are stable.
float3 mjRoomFill(float3 room){
    float3 light=saturate(room);
    return light+light*(1.-light)*float3(.06,.215,.026);
}
#endif
