// Reduce the unobstructed backdrop by four in each dimension. The source
// is already resolved. A tent spanning eight source pixels suppresses
// undersampling of fine detail at large circles of confusion.
Texture2D<float4> backdrop:register(t0);
SamplerState linearWrap:register(s0);
cbuffer Layout:register(b0){float2 outputTexel;}
float4 psMain(float4 pos:SV_Position):SV_Target{
    uint w,h;backdrop.GetDimensions(w,h);
    float2 d=1./float2(w,h);
    float2 uv=pos.xy*outputTexel;
    float4 sum=0.;
    [unroll] for(int y=-3;y<=3;y+=2){
        [unroll] for(int x=-3;x<=3;x+=2){
            float2 tap=clamp(uv+d*float2(x,y),.5*d,1.-.5*d);
            sum+=backdrop.SampleLevel(linearWrap,tap,0)*float((4-abs(x))*(4-abs(y)));
        }
    }
    return sum/64.;
}
