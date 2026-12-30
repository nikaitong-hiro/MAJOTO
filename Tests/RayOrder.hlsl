// A moving half-width occluder casts an analytically testable mask.
// The receiver covers the full target. Red is blocked and green is clear.
cbuffer Params:register(b0){float4 size;}
struct Interpolated { float4 p:SV_Position; };
Interpolated vsMain(float3 p:POSITION){
    Interpolated o;
    o.p=float4(p,1.);
    return o;
}
RaytracingAccelerationStructure scene:register(t0,space1);
float4 psMain(Interpolated i):SV_Target {
    RayDesc ray;
    ray.Origin=float3(i.p.xy/size.xy,0.);
    ray.Direction=float3(0.,0.,1.);
    ray.TMin=.01;
    ray.TMax=2.;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(scene,0,255,ray);
    query.Proceed();
    return query.CommittedStatus()==COMMITTED_TRIANGLE_HIT?float4(1,0,0,1):float4(0,1,0,1);
}
float4 psColour(Interpolated i):SV_Target {
    return size;
}
Texture2D<float4> colour:register(t0);
float4 psCopy(Interpolated i):SV_Target {
    return colour.Load(int3(int2(i.p.xy),0));
}
