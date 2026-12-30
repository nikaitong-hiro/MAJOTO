float4 psMain(float4 pos:SV_POSITION) : SV_TARGET {
    uint2 p=uint2(pos.xy);
    return float4(p.x==0,p.y==3,(p.x+2*p.y)%5==0,1);
}
