#ifndef MAJOTO_HORIZON_HLSLI
#define MAJOTO_HORIZON_HLSLI
// Evaluate at pixel frequency before branching. Keep the half-width stable
// during a camera roll and avoid a hard switch for a grazing ray.
float mjWaterCoverage(float rayY) {
    float width=max(length(float2(ddx(rayY),ddy(rayY))),1e-6);
    return 1.-smoothstep(-width,width,rayY);
}
// Restrict the sample to the range over which the water material has contrast.
// This keeps sky helper lanes finite even across the plane's vanishing line.
float3 mjWaterPoint(float3 eyePos,float3 ray,float planeY,float farLimit) {
    float height=eyePos.y-planeY;
    float distance=min(abs(height)/max(1e-7,-ray.y*sign(height)),farLimit);
    return eyePos+ray*distance;
}
#endif
