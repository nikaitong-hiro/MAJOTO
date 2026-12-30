#include "Frame.hlsli"
Texture2D map : register(t0);
SamplerState linearWrap : register(s0);
static const float pi=3.141592654;
struct Screen {
    float4 position:SV_Position;
    float2 plane:TEXCOORD;
    float4 ink:COLOR;
};
Screen vsMain(float3 p:POSITION,float3 n:NORMAL,float4 c:COLOR,float2 uv:TEXCOORD){
    Screen o;o.position=float4(p,1);o.plane=options.w==2?uv:p.xy;o.ink=c;return o;
}
float fbm(float2 x){
    float t=0;
    [unroll] for(int i=0;i<6;++i){
        t+=noise(x)*(.52*exp2(-i));
        x=mul(float2x2(1.72,-1.18,1.18,1.72),x)+1.81;
    }
    return t;
}
float3 skyColor(float3 ray,float2 uv){
    float3 p=ray*650;
    float3 g=abs(ray);
    float2 stars=g.x>g.y && g.x>g.z?p.zy:g.y>g.z?p.xz:p.xy;
    float f=hash2(floor(stars));
    float lum=saturate(1.-4.5*length(frac(stars)-.5));
    float band=pow(saturate(1.-abs(dot(ray,normalize(float3(.34,-.9,.9))))),7.);
    float nebula=band*(.24+.76*fbm(ray.xy*8.7+ray.z*3.));
    return float3(.005,.012,.025)+nebula*float3(.056,.072,.109)
          +lum*smoothstep(.984,1.,f)*float3(.68,.77,.88);
}
float4 survey(float2 uv){
    uv.y=clamp(uv.y,.5/2160.,1.-.5/2160.);
    return map.SampleLevel(linearWrap,uv,0);
}
float altitude(float4 s){return dot(s.rg,float2(65280.,255.))-11000.;}
float2 coords(float3 n){
    return float2(atan2(n.y,n.x)/(2*pi),.5-asin(clamp(n.z,-1.,1.))/pi);
}
float2 sampleAt(float2 uv){return uv+float2(.5/4320.,.5/2160.);}
float3 earth(float3 n,float3 V,float3 L,float2 uv,float shade,float facing){
    float2 at=sampleAt(uv);
    float4 relief=survey(at);
    float h=altitude(relief);
    float dx=altitude(survey(at+float2(1./4320,0)))-altitude(survey(at-float2(1./4320,0)));
    float dy=altitude(survey(at+float2(0,1./2160)))-altitude(survey(at-float2(0,1./2160)));
    float hill=clamp(1.+(-dx+dy)*.00053,.49,1.46);
    float land=smoothstep(.24,.77,relief.b);
    float coastal=1.-smoothstep(10.,1500.,-h);
    float latitude=abs(n.z);
    float3 wt=pow(abs(n),4.);
    wt/=max(.001,wt.x+wt.y+wt.z);
    float moisture=dot(wt,float3(fbm(n.yz*14.),fbm(n.xz*14.),fbm(n.xy*14.)));
    float ridges=dot(wt,float3(fbm(n.yz*390.),fbm(n.xz*390.),fbm(n.xy*390.)));
    float dry=1.-smoothstep(.07,.30,abs(latitude-.407+moisture*.24-.11));
    dry=saturate(dry*1.18+(.45-moisture)*1.43-.08);
    dry*=1.-.89*smoothstep(.20,.31,uv.x)*(1.-smoothstep(.345,.385,uv.x))*smoothstep(.21,.38,uv.y);
    float3 soil=lerp(float3(.105,.279,.196),float3(.44,.46,.27),saturate(.36+latitude*.42+(.49-moisture)*1.1));
    soil=lerp(soil,float3(.84,.69,.46),dry);
    soil=lerp(soil,float3(.49,.42,.34),smoothstep(740.,3370.,h));
    soil=lerp(soil,float3(.86,.91,.92),smoothstep(3970.,5530.,h+pow(latitude,5.)*5200.+(ridges-.5)*1210.));
    soil*=hill*(.81+.35*ridges);
    float3 sea=lerp(float3(.024,.103,.208),float3(.036,.25,.341),coastal*.87+.12*ridges);
    sea+=pow(saturate(dot(reflect(-L,n),V)),83.)*float3(.38,.36,.28);
    float3 base=lerp(sea,soil,land);
    base=lerp(base,float3(.84,.92,.98),smoothstep(.946,.99,latitude+.034*(ridges-.5)));
    float3 day=base*(.78+.38*shade)+float3(.024,.094,.17)*pow(1.-facing,1.4);
    float3 night=base*float3(.12,.18,.32)+float3(.004,.012,.032);
    night+=float3(1.,.64,.27)*relief.a*1.8;
    float sunlit=smoothstep(-.115,.27,shade);
    float3 color=lerp(night,day,sunlit);
    if(options.x>0){
        float3 q=n*8.3+eye.w;
        float3 weight=wt;
        float tide=dot(weight,float3(fbm(q.yz),fbm(q.xz),fbm(q.xy)));
        q=q*3.93+tide*2.61;
        float z=dot(weight,float3(fbm(q.yz),fbm(q.xz),fbm(q.xy)));
        float w=fbm(q.xy*2.2+q.z+z);
        float cloud=smoothstep(.49,.692,.38*tide+.48*z+.14*w);
        color=lerp(color,lerp(float3(.101,.156,.228),float3(.91,.94,1.),sunlit),cloud*.81);
    }
    return color;
}
float3 analog(int body,float3 n,float2 uv){
    float a=fbm(n.xy*6+n.z*4),b=fbm(n.xy*20-n.z*7);
    float detail=fbm(n.yz*168+n.x*66);
    float band=.5+.5*sin(n.z*66+3*b+2*a+detail);
    float wave=.5+.5*sin(n.z*30+3*a);
    if(body==0)return float3(1.,.58,.08)*(.74+.92*detail)+float3(.23,.05,0)*b;
    if(body==5 || body==6){
        float3 lo=body==5?float3(.47,.22,.115):float3(.6,.49,.31);
        float3 hi=body==5?float3(.94,.849,.715):float3(.92,.82,.58);
        float3 base=lerp(lo,hi,saturate(.29*band+.38*wave+.42*b));
        if(body==5){
            float r=length((uv-float2(.034,.563))*float2(1.2,1.));
            base=lerp(base,float3(.79,.32,.17),1.-smoothstep(.013,.026,r+.005*detail));
        }
        return base*(.87+.26*detail);
    }
    if(body==7)return float3(.47,.84,.86)*(.80+.07*band+.14*a);
    if(body==8)return float3(.13,.32,.85)*(.77+.20*wave+.19*b);
    if(body==2)return lerp(float3(.65,.36,.08),float3(1.,.93,.68),saturate(.66*a+.45*b+.16*wave));
    if(body==4)return lerp(float3(.36,.139,.074),float3(.964,.585,.363),.4*a+.35*b+.28*detail)+.41*smoothstep(.97,.999,abs(n.z));
    float3 rock=body==1?float3(.59,.52,.42):float3(.73,.745,.765);
    return rock*(.25+.48*b+.29*a+.3*detail);
}
float4 psMain(Screen input):SV_Target0{
    if(options.w==2){
        float alpha=input.ink.a==0?1:map.SampleLevel(linearWrap,input.plane,0).r;
        return float4(lerp(float3(.038,.087,.134),input.ink.rgb,alpha),1);
    }
    if(options.w>0)return input.ink;
    int body=(int)options.y;
    float3 up=clip[0].xyz,right=clip[1].xyz,north=clip[2].xyz;
    float3 dir=normalize(-up+right*input.plane.x*eye.x+north*input.plane.y*eye.y);
    float3 o=model[0].xyz;
    float3 stretch=float3(1,1,eye.z);
    float3 r=dir*stretch,org=o*stretch;
    float d=dot(r,r),b=-dot(r,org);
    float m=dot(org,org)-1.;
    float disc=b*b-d*m;
    float3 col=skyColor(dir,input.plane);
    float3 L=normalize(light.xyz);
    float depth=1e8;
    if(disc>=0 && b>0){
        depth=m/(b+sqrt(disc));
        float3 pos=o+depth*dir;
        float3 n=normalize(pos*stretch*stretch);
        if(body==3 && model[0].w<.47){
            [unroll]for(int j=0;j<3;++j){
                float4 cell=survey(sampleAt(coords(n)));
                float height=altitude(cell)*step(.5,cell.b)/6378137.;
                pos=o+dir*(depth-height/max(.14,dot(n,-dir)));
                n=normalize(pos*stretch*stretch);
            }
        }
        float2 uv=coords(n);
        float facing=saturate(dot(-dir,n)),shade=dot(n,L);
        float limb=pow(1.-facing,3.45);
        if(body==3){
            col=earth(n,-dir,L,uv,shade,facing);
            col+=float3(.16,.47,.91)*limb*saturate(shade+.38);
        }else{
            col=analog(body,n,uv);
            if(body!=0)col=col*(.14+.93*pow(saturate(shade),.62))+.081*limb;
        }
        if(options.z>0){
            float2 g=uv*float2(24,12);
            float2 delta=abs(frac(g+.5)-.5)/max(fwidth(g),.00001);
            col=lerp(col,float3(.75,.915,1.),.36*(1-smoothstep(.0,1.35,min(delta.x,delta.y))));
        }
    }else if(body==3 || body==0){
        float h=max(0.,sqrt(max(0.,1.-disc/d))-1.);
        float3 lit=normalize(org+r*b/d);
        if(body==3)col+=float3(.12,.42,.91)*exp(-h*72)*saturate(dot(lit,L)+.29);
        else col+=float3(.89,.29,.044)*exp(-h*4);
    }
    if(body==6 && abs(dir.z)>.00001){
        float t=-o.z/dir.z;
        float radius=length(o+dir*t);
        if(t>0 && t<depth && radius>1.22 && radius<2.27){
            float grain=.53+.2*sin(radius*91)+.22*noise(float2(radius*270,4));
            float gap=1.-smoothstep(.008,.032,abs(radius-1.982));
            col=lerp(col,float3(.94,.826,.67)*grain,.83-.79*gap);
        }
    }
    return float4(saturate(col),1);
}
