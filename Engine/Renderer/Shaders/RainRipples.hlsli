// Deterministic drop events in world-space. No frame index or camera input.
// Output xy is the local radial slope, z is a signed crest contribution.
#ifndef MJ_RAIN_RIPPLES
#define MJ_RAIN_RIPPLES 1
#endif
#ifndef MJ_RAIN_INCLUDED
#define MJ_RAIN_INCLUDED
#if MJ_RAIN_RIPPLES
uint mjRainMix(uint x) {
    x ^= x >> 16; x *= 0x7feb352du;
    x ^= x >> 15; x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
float mjRainUnit(uint x) { return float(mjRainMix(x) >> 8) * (1./16777216.); }
float mjRainGradient(int2 cell,float2 delta) {
    uint h=mjRainMix(asuint(cell.x)*0xb5297a4du + asuint(cell.y)*0x68e31da4u);
    float2 g=(float2(h & 1u,(h >> 1) & 1u)*2.-1.)*((h&4u)?float2(1.,.4142):float2(.4142,1.));
    float t=max(0.,.5-dot(delta,delta));
    return t*t*t*t*dot(delta,g);
}
// Simplex noise varies the density of showers, not the centre of an existing wave.
float mjRainShower(float2 p) {
    int2 ij=int2(floor(p+(p.x+p.y)*.366025404));
    float2 a=p-float2(ij)+(ij.x+ij.y)*.211324865;
    int2 side=a.x>a.y?int2(1,0):int2(0,1);
    return 64.*(mjRainGradient(ij,a)+mjRainGradient(ij+side,a-float2(side)+.211324865)
              +mjRainGradient(ij+1,a-.577350269));
}
float3 mjRainLayer(float2 p,float seconds,float density,float footprint,uint seed) {
    float3 sum=0.;
    float aa=1.-smoothstep(.032,.108,footprint);
    if(aa<=0.)return sum;
    int2 baseCell=int2(floor(p));
    // A ring can span a cell boundary. Support is less than one cell.
    [loop]for(int j=-1;j<=1;j++) [loop]for(int i=-1;i<=1;i++){
        int2 cell=baseCell+int2(i,j);
        uint id=mjRainMix(asuint(cell.x)*0x86e5ac4du ^ asuint(cell.y)*0x9e3779b9u ^ seed);
        float cycle=seconds*(.82+.71*mjRainUnit(id+1u))+mjRainUnit(id+2u);
        float age=frac(cycle);
        uint eventId=mjRainMix(id+asuint(int(floor(cycle)))*0x632be5abu);
        float weight=smoothstep(-.09,.09,density-mjRainUnit(eventId+3u));
        if(weight<=0.)continue;
        float2 centre=float2(cell)+float2(mjRainUnit(eventId),mjRainUnit(eventId+1u));
        float2 r=p-centre;
        float dist=length(r);
        float size=mjRainUnit(eventId+2u);
        float radius=age*(.37+.30*size);
        float d=dist-radius;
        if(abs(d)>.23)continue;
        float envelope=smoothstep(0.,.08,age)*(1.-smoothstep(.28,1.,age));
        float width=.044+.038*age;
        float amp=aa*weight*envelope*(.4+.6*size)*exp2(-1.27*d*d/(width*width));
        float s,c; sincos((73.-17.*size)*d,s,c);
        sum+=float3(r/max(dist,.018)*s,c)*amp;
    }
    return sum;
}
#endif
float3 mjRainRipples(float2 metres,float seconds,float cellsPerMetre,float strength) {
#if MJ_RAIN_RIPPLES
    float2 p=metres*cellsPerMetre;
    float footprint=max(length(ddx(p)),length(ddy(p)));
    if(strength<=0. || footprint>=.108)return 0.;
    float density=.59+.40*mjRainShower(p*.159+float2(seconds*.135,-seconds*.073));
    float3 a=mjRainLayer(p,seconds,density,footprint,319271u);
    float2x2 turn=float2x2(.8,-.6,.6,.8);
    float3 b=mjRainLayer(mul(turn,p)*1.71+float2(12.87,-9.1),seconds*1.17,density*.72,footprint*1.71,710719u);
    return strength*(a+.68*float3(mul(b.xy,turn),b.z));
#else
    return 0.;
#endif
}
#endif
