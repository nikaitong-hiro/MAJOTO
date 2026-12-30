#include "Toon.hlsli"
float4 vsMain(uint id:SV_VertexID):SV_POSITION {
    return float4(id==1?3.:-1.,id==2?-3.:1.,.5,1.);
}
float4 psMain(float4 p:SV_POSITION):SV_TARGET{
    float x=p.x/512.;
    float y=floor(p.y/32.);
    float knee=.2+.24*y;
    float g=y==3.?.84:.018*(y+1.);
    float3 mapped=mjToonShoulder(float3(3.25*x-.15,x,.25),knee);
    float depth=.02+200.*y;
    float projected=mjToonExpand(float3(0.,0.,depth),float3(x,0.,-1.),.006).x*100./depth;
    return float4(mapped.r,mjToonBand(x,.5,.03*y,.04),mjToonContour(.5-x,g,2.),projected);
}
