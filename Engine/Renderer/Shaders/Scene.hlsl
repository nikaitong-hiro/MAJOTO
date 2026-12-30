#include "Frame.hlsli"
Texture2D albedo : register(t0);
Texture2D<float> depth : register(t1);
SamplerState linearWrap : register(s0);
SamplerComparisonState pcf : register(s1);
struct VOut {
    float4 position : SV_Position;
    float3 world : POSITION;
    float3 norm : NORMAL;
    float4 color : COLOR;
    float2 tex : TEXCOORD;
    float4 projected : TEXCOORD1;
};
VOut vsMain(float3 p:POSITION,float3 n:NORMAL,float4 color:COLOR,float2 uv:TEXCOORD) {
    VOut v;
    float4 w=mul(model,float4(p,1));
    v.world=w.xyz;
    if(options.x==3) w.y=2*eye.z-w.y;
    v.position=mul(clip,w);
    v.projected=v.position;
    float3x3 m=(float3x3)model;
    float3x3 invT=float3x3(cross(m[1],m[2]),cross(m[2],m[0]),cross(m[0],m[1]));
    v.norm=normalize(mul(invT,n));
    v.color=color*tint;
    v.tex=options.x==7?p.xz:uv;
    return v;
}
VOut vsInstances(float3 p:POSITION,float3 n:NORMAL,float4 color:COLOR,float2 uv:TEXCOORD,
                 float4 x:INSTANCE0,float4 y:INSTANCE1,float4 z:INSTANCE2,float4 pigment:INSTANCE3) {
    float4 local=float4(p,1);
    float3x3 cofactor=float3x3(cross(y.xyz,z.xyz),cross(z.xyz,x.xyz),cross(x.xyz,y.xyz));
    float3 normal=mul(cofactor,n)*(dot(x.xyz,cofactor[0])<0?-1.:1.);
    return vsMain(float3(dot(x,local),dot(y,local),dot(z,local)),normal,color*pigment,uv);
}
float visibility(float3 p){
    float3 q=mul(sun,float4(p,1));
    float2 uv=q.xy*float2(.5,-.5)+.5;
    if(any(abs(q.xy)>.999) || q.z<=0 || q.z>=1) return 1;
    float v=0;
    [unroll] for(int i=-1;i<=1;i++) [unroll] for(int j=-1;j<=1;j++)
        v+=depth.SampleCmpLevelZero(pcf,uv+float2(i,j)/2048.0,q.z-.00028);
    return lerp(v/9,1,smoothstep(.88,.99,max(abs(q.x),abs(q.y))));
}
float3 fresnel(float3 f0,float c){return f0+(1-f0)*pow(1-saturate(c),5);}
float3 brdf(float3 base,float3 N,float3 L,float3 V,float rough,float metal,float shade){
    float3 H=normalize(V+L);
    float nl=saturate(dot(N,L)),nv=max(.001,saturate(dot(N,V))),nh=saturate(dot(N,H));
    float a2=pow(rough,4);
    float d=nh*nh*(a2-1)+1;
    float D=a2/(3.141593*d*d);
    float k=(rough+1)*(rough+1)/8;
    float G=nv/(nv*(1-k)+k)*nl/(nl*(1-k)+k);
    float3 f0=lerp(.04.xxx,base,metal);
    float3 F=fresnel(f0,dot(H,V));
    float3 spec=D*F*G/max(.001,4*nl*nv);
    float3 diffuse=(1-F)*base*(1-metal)/3.141593;
    float3 key=options.w==1?float3(10.5,6.2,3.4):options.w==2?float3(3.4,3.7,4):float3(5.4,4.89,4.2);
    float3 ambient=lerp(float3(.12,.10,.085),float3(.40,.51,.64),saturate(.5*N.y+.5));
    float3 R=reflect(-V,N);
    float3 hemi=lerp(float3(.12,.13,.12),float3(.50,.73,1.06),saturate(.5*R.y+.5));
    return (diffuse+spec)*nl*shade*key+ambient*base*(1-metal)+
           hemi*fresnel(f0,nv)*(1-.79*rough)*(.48+.52*shade);
}
float4 water(VOut v,float3 V,float3 L,float s){
    float2 p=v.tex*float2(2.8,1.4), flow=float2(.12,-1.7)*options.y;
    float a=noise(p+flow),b=noise(p*3.2+flow*1.8);
    float c=noise(p*1.4+float2(7.3,19)+flow);
    float2 ripple=float2(a+c*.3-.65,b-.5);
    float3 n=normalize(float3(ripple.x*.34,1,ripple.y*.5));
    float2 uv=v.projected.xy/v.projected.w*float2(.5,-.5)+.5;
    float3 reflected=albedo.SampleLevel(linearWrap,clamp(uv+ripple*.047,.003,.997),0).rgb;
    float f=.12+.86*pow(1-saturate(dot(n,V)),4);
    float foam=smoothstep(.715,.94,a*.65+b*.35);
    float spec=pow(saturate(dot(reflect(-L,n),V)),170)*s;
    float3 base=lerp(float3(.009,.117,.15),float3(.035,.43,.45),a*.7+.3*b)*(.48+.52*s);
    float3 color=lerp(base,reflected,f)+float3(.72,.93,.94)*foam+float3(7,5.4,4)*spec;
    return float4(color,saturate(eye.w+f*.32+foam));
}
float4 river(VOut v,float3 V,float3 L,float shade){
    float depthM=v.color.r;
    float2 velocity=v.color.gb;
    float speed=length(velocity);
    float2 pos=v.tex;
    float2 flow=velocity*.18+float2(.11,-.046);
    float2 a=pos*float2(1.65,2.3)-flow*options.y;
    float r=noise(a),q=noise(a*2.7+float2(.3,1.)*options.y);
    float fine=noise(pos*float2(6,9)-flow*(options.y*2.4));
    float2 ripple=float2(r+.4*q-.7,q+.33*fine-.665);
    float3 n=normalize(v.norm+float3(ripple.x,0,ripple.y)*(.13+.24*saturate(speed*.27)));
    float fres=.07+.8*pow(1-saturate(dot(n,V)),4);
    float2 uv=v.projected.xy/v.projected.w*float2(.5,-.5)+.5;
    float3 reflection=albedo.SampleLevel(linearWrap,clamp(uv+ripple*.024,.003,.997),0).rgb;
    if(pos.x<16) reflection=lerp(reflection,float3(.43,.69,.91),.52);
    float3 base=lerp(float3(.04,.50,.44),float3(.004,.093,.154),saturate(depthM*.4));
    base=lerp(base,float3(.24,.18,.074),saturate(v.color.a*32));
    float waves=smoothstep(.38,.91,.43*r+.34*q+.23*fine);
    float turbulence=saturate(speed*.15+length(v.norm.xz)*1.5);
    float foam=waves*turbulence;
    float shine=pow(saturate(dot(reflect(-L,n),V)),180)*shade;
    float3 color=lerp(base*(.72+.44*r)*(.48+.52*shade),reflection,fres);
    color+=float3(.57,.78,.81)*foam+float3(4.5,3.9,3.2)*shine;
    return float4(color,saturate(.15+.73*smoothstep(.01,.42,depthM)+foam+fres));
}
float4 psMain(VOut v) : SV_Target0 {
    if(options.x==1) return tint;
    if(options.x==5) return frac(dot(floor(v.tex*9),.5.xx))>.25?float4(2,0,1,1):float4(.007,.007,.007,1);
    if(options.x==3 && v.world.y<eye.z+.001) discard;
    float3 N=normalize(v.norm);
    float3 cam=options.x==3?float3(0,2*eye.z,0):0;
    float3 L=normalize(light.xyz),V=normalize(cam-v.world);
    if(v.color.a>=4 && options.x==0){
        float age=saturate(v.color.a-4);
        float grain=noise(v.tex*6+options.y*.19);
        float density=(.83-.76*age)*saturate(abs(dot(V,N))*.55+.32*grain+.18);
        float dither=frac(52.982*frac(dot(floor(v.position.xy),float2(.06711056,.00583715))));
        if(density<dither) discard;
        return float4(float3(.60,.72,.83)*(.8+.21*grain+.14*saturate(dot(L,N))),1);
    }
    float s=options.z==1 ? visibility(v.world+N*.012) : 1;
    if(options.x==4) return water(v,V,L,s);
    if(options.x==7) return river(v,V,L,s);
    float3 c=v.color.rgb*(options.x==6?1:albedo.SampleLevel(linearWrap,v.tex,0).rgb);
    if(options.x==2) return float4(c,1);
    float wet=options.w==2?saturate((N.y+.08)*1.5)*smoothstep(.1,.72,noise(v.tex*.67)):0;
    if(eye.w>=10){
        float2 p=v.tex;
        if(eye.w==12) p*=5;
        float m=noise(p*1.72)*.46+noise(p*5.32)*.28+noise(p*16)*.16+noise(p*49)*.10;
        if(eye.w==11){
            float grain=noise(float2(p.x*85+m*4,p.y*3.5)+m*.71);
            float ring=sin(31*grain+162*p.x+4*m);
            c*=.77+.22*grain+.10*m+.035*ring;
        }else if(v.color.a>1.5){
            c*=.52+.83*m+.24*noise(p*47);
        }else{
            float veins=smoothstep(.39,.54,abs(m-.5)+.13*noise(p*106));
            c*=.53+.73*m+.18*noise(p*65)-.31*veins;
            c+=float3(.03,.03,.022)*smoothstep(.44,.56,m);
        }
        N=normalize(N+.09*float3(noise(33*p)-.5,noise(22*p+12)-.5,noise(47*p-12)-.5));
    }
    float rough=clamp(lerp(eye.x,.13,wet),.08,1);
    float3 base=pow(abs(c),2.2)*(1-.29*wet);
    float3 col=brdf(base,N,L,V,rough,eye.y,s);
    if(v.color.a<.8) col=base*4;
    float d=length(cam-v.world);
    float haze=1-exp(-(options.w==2?.014:.0055)*max(0,d-16));
    float3 fog=lerp(float3(.37,.56,.76),float3(1.63,1.08,.55),pow(saturate(dot(-V,L)),6));
    return float4(lerp(col,fog,haze),1);
}
