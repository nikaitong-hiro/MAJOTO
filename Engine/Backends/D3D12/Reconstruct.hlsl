Texture2D<float4> source : register(t0);
SamplerState bilinear : register(s0);

// The separable [1,3,3,1]/8 filter takes four bilinear taps. Bound the
// sample centres to avoid the opposite screen border with a wrapping sampler.
float4 psMain(float4 pos : SV_Position) : SV_Target {
    uint w,h;
    source.GetDimensions(w,h);
    float2 inv=1./float2(w,h);
    float4 color=0;
    [unroll]for(int j=-1;j<=1;j+=2)
    [unroll]for(int i=-1;i<=1;i+=2){
        float2 texel=clamp(2.*pos.xy+.75*float2(i,j),.5,float2(w,h)-.5);
        color+=source.SampleLevel(bilinear,texel*inv,0);
    }
    return color*.25;
}
