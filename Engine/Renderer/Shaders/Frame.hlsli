cbuffer Frame : register(b0) {
    row_major float4x4 clip;
    row_major float4x4 model;
    float4 tint;
    float4 eye;
    float4 light;
    float4 options;
    row_major float3x4 sun;
};
float hash2(float2 p) {
    float3 p3 = frac(float3(p.xyx) * 0.1031);
    p3 += dot(p3,p3.yzx+33.33);
    return frac((p3.x+p3.y)*p3.z);
}
float noise(float2 p) {
    float2 i=floor(p), f=frac(p);
    f=f*f*(3-2*f);
    return lerp(lerp(hash2(i),hash2(i+float2(1,0)),f.x),
                lerp(hash2(i+float2(0,1)),hash2(i+1),f.x),f.y);
}
