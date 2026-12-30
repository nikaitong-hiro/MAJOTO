// Allow a different background each frame without a fixed optimized RTV clear value.
cbuffer Clear : register(b0) { float4 background; }
float4 vsMain(uint id : SV_VertexID) : SV_Position {
    return float4(id==1 ? 3. : -1.,id==2 ? 3. : -1.,0.,1.);
}
float4 psMain() : SV_Target { return background; }
