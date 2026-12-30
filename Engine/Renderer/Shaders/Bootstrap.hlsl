// Bootstrap geometry requires no vertex buffer. Coordinates are in clip space.
struct Vertex {
    float4 position : SV_Position;
    float3 tint : COLOR0;
};

Vertex vsMain(uint id : SV_VertexID) {
    float2 points[3] = {float2(0, 0.65), float2(0.6, -0.45), float2(-0.6, -0.45)};
    float3 colors[3] = {float3(0.18, 0.9, 0.76), float3(0.1, 0.4, 0.89), float3(0.96, 0.73, 0.2)};
    Vertex v;
    v.position = float4(points[id], 0.5, 1);
    v.tint = colors[id];
    return v;
}

float4 psMain(Vertex v) : SV_Target0 {
    return float4(v.tint, 1);
}
