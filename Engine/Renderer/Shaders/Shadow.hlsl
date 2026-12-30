#include "Frame.hlsli"
float4 vsMain(float3 p : POSITION) : SV_Position {
    return float4(mul(sun,mul(model,float4(p,1))),1);
}
