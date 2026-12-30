#include "Frame.hlsli"
Texture2D atlas : register(t0);
Texture2D<float> occluders : register(t1);
SamplerComparisonState depthSampler : register(s1);
SamplerState linearWrap : register(s0);
struct Pixel {
    float4 position:SV_Position;
    centroid float3 world:TEXCOORD0;
    float4 ink:COLOR;
    float2 uv:TEXCOORD1;
};
Pixel vsMain(float3 p:POSITION,float3 n:NORMAL,float4 c:COLOR,float2 uv:TEXCOORD){
    Pixel o;
    o.ink=c;o.uv=uv;o.world=p;
    if(options.w==1||options.w==2){
        o.position=float4(p.xy,options.w==1?0.:1.,1.);
    }else{
        if(options.w==3){
            p+=n*(1.-smoothstep(8.,15.,length(p.xz-tint.xz)));
        }else{
            float morph=smoothstep(410,955,length(p.xz-eye.xz));
            p.y=lerp(p.y,n.x,morph);
            o.ink.yz=lerp(n.yz,c.yz,morph);
        }
        float3 d=p-eye.xyz;
        o.world=p;
        o.position=float4(dot(d,clip[0].xyz)/options.x,dot(d,clip[1].xyz)/options.y,eye.w,dot(d,clip[2].xyz));
    }
    return o;
}
// Hash integer lattice corners consistently even at kilometre-scale coordinates.
float corner(int2 i){
    uint h=asuint(i.x)*0x9e3779b9u+asuint(i.y)*0x617fda55u;
    h=(h^(h>>16))*0x7feb352du;h=(h^(h>>15))*0x846ca68bu;
    return float((h^(h>>16))>>8)*(1./16777216.);
}
float grainAt(float2 p){
    int2 i=int2(floor(p));
    float2 f=frac(p);f=f*f*(3.-2.*f);
    return lerp(lerp(corner(i),corner(i+int2(1,0)),f.x),
                lerp(corner(i+int2(0,1)),corner(i+1),f.x),f.y);
}
float detail(float2 a){
    float h=.54*noise(a)+.28*noise(2.07*a+6.1);
    return h+.13*noise(a*4.2)+.05*noise(a*8.53);
}
float3 atmosphere(float3 d){
    float k=saturate(dot(d,light.xyz));
    float3 sky=lerp(float3(.96,.845,.694),float3(.155,.45,.69),saturate(sqrt(max(0,d.y)) *1.44));
    sky+=float3(.28,.19,.105)*pow(k,9)+float3(.9,.7,.4)*pow(k,850);
    float2 at=d.xz/max(.055,d.y+.15);
    float cloud=detail(at*float2(1.8,3.5)+5.5);
    return lerp(sky,float3(1,.935,.833),.69*smoothstep(.54,.79,cloud)*smoothstep(.015,.15,d.y));
}
float contact(float3 p){
    float3 q=mul(sun,float4(p-tint.xyz,1));
    float edge=max(abs(q.x),abs(q.y));
    if(edge>=1.||q.z<0.||q.z>=1.)return 1.;
    float coverage=0;
    [unroll]for(int y=-1;y<=1;y++)[unroll]for(int x=-1;x<=1;x++)
        coverage+=occluders.SampleCmpLevelZero(depthSampler,.5+float2(.5,-.5)*q.xy+float2(x,y)/2048.,q.z-.00024);
    return lerp(coverage/9.,1.,smoothstep(.78,.98,edge));
}
// Local occlusion of diffuse skylight, distinct from the sun's directional shadow.
float shoeAmbient(float3 p,float4 shoe){
    float3 d=p-shoe.xyz;
    return 1.-.48*shoe.w*exp2(-dot(d.xz,d.xz)*83.-d.y*d.y*44.);
}
float4 psMain(Pixel v):SV_Target{
    if(options.w==2){
        float a=v.ink.a==0?1:atlas.SampleLevel(linearWrap,v.uv,0).r;
        return float4(lerp(float3(.038,.087,.134),v.ink.rgb,a),1);
    }
    if(options.w==1){
        float3 dir=normalize(clip[2].xyz+v.world.x*options.x*clip[0].xyz+v.world.y*options.y*clip[1].xyz);
        return float4(atmosphere(dir),1);
    }
    float3 p=v.world,delta=p-eye.xyz;
    if(options.w==3){
        float shadow=light.w>0?contact(p):1.;
        return float4(v.ink.rgb*lerp(float3(.37,.45,.58),float3(1.,.97,.88),shadow),1.);
    }
    float3 n=normalize(cross(ddx(p),ddy(p)));
    if(n.y<0)n=-n;
    float3 smoothNormal=normalize(float3(v.ink.y,1.,v.ink.z));
    n=normalize(lerp(smoothNormal,n,.08+.11*(1-smoothNormal.y)));
    float2 st=p.xz+float2(-.43,.72)*p.y;
    float slope=1-n.y;
    float d=length(delta);
    float broad=detail(st*.003);
    float patch=detail(st*.034);
    float2 uv=mul(float2x2(.8,.6,-.6,.8),st);
    float grain=lerp(grainAt(uv*.68),.5,smoothstep(450.,2400.,d));
    float rock=smoothstep(.083,.265,slope+.11*(patch-.5)+.135*(broad-.48));
    float shelf=smoothstep(1760,2690,p.y+245*(broad-.5));
    float3 granite=lerp(float3(.39,.35,.32),float3(.79,.736,.65),saturate(.34*patch+.71*broad+.18*grain));
    float3 green=lerp(float3(.075,.157,.132),float3(.315,.386,.174),saturate(.76*patch+.6*broad-.265));
    float meadow=(1-smoothstep(1214.,1252.,p.y))*smoothstep(.375,.68,broad);
    float3 soil=lerp(green,float3(.656,.58,.267),meadow);
    float3 material=lerp(soil,granite,saturate(rock+shelf*(.54+.52*broad)));
    float span=max(length(ddx(st)),length(ddy(st)));
    if(d<110.){
        float2 warp=uv+float2(grain,grainAt(st*.9))*.46;
        float tufts=grainAt(warp*3.3)-.5;
        float blades=grainAt((st+tufts*.066)*float2(12.,8.))-.5;
        float flecks=grainAt(uv*44.)-.5;
        float clump=.29*tufts*(1.-smoothstep(.06,.31,span))+
                    .26*blades*(1.-smoothstep(.02,.085,span))+
                    .21*flecks*(1.-smoothstep(.006,.022,span));
        material*=1+clump*(1-smoothstep(68.,110.,d));
    }
    float frost=smoothstep(2690.,2990.,p.y-430*slope+224*(patch-.5));
    material=lerp(material,float3(.92,.92,.90),frost);
    float fleck=(.56*grain+.44*grainAt(st*.177))-.5;
    material*=1+(.22+.20*(1-rock))*fleck*(1-smoothstep(1800,7600,d));
    float sun=saturate(dot(n,light.xyz));
    float shade=smoothstep(.02,.98,v.ink.r);
    float shadow=light.w>0?contact(p):1.;
    shade*=shadow;
    float3 ambient=float3(.116,.177,.25)*(.48+.52*n.y);
    float3 lit=material*(float3(.35,.44,.56)+float3(1.06,.86,.56)*sun*shade)+ambient*.31;
    lit*=lerp(.72,1.,shadow);
    if((model[0].w+model[1].w)>0.&&d<12.){
        float3 local=p-tint.xyz;
        lit*=shoeAmbient(local,model[0])*shoeAmbient(local,model[1]);
    }
    float3 haze=lerp(float3(.48,.62,.734),float3(.99,.837,.641),pow(saturate(dot(normalize(delta),light.xyz)),4.));
    lit=lerp(lit,haze,1-exp(-d*.000113));
    return float4(lit,1);
}
