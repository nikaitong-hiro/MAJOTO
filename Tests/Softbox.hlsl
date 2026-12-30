#include "Softbox.hlsli"
float4 psMain(float4 p:SV_Position):SV_Target{
    uint lane=uint(p.x)/64;
    float3 z=float3(0.,0.,1.);
    float3 up=float3(0.,1.,0.);
    float3 c=.86;
    float power=lane==0?0.:1.;
    if(p.y<16.){
        float2 coord=float2(0.,lane==1?-.4:-1.4);
        float3 skin=mjStudioFace(.93,coord,lane==4?-z:z,lane==2?0.:1.,lane==3?1.:0.,power);
        return float4(skin,1.);
    }
    if(p.y<32.){
        float3 d=lane==1?.08:lane==2?float3(.96,.14,.50):.89;
        return float4(mjStudioStrand(.83,d,z,lane==4?-z:z,power),1.);
    }
    if(p.y>=40.&&p.y<64.){
        // Sample the same lobe with reversed fibres, a missing or
        // degenerate tangent, opposed directions and a subpixel change.
        float sine=lane==6?0.:lane==7&&((uint)p.x&1)?.14:.675;
        float3 n=float3(sine,0.,sqrt(1.-sine*sine));
        float3 t=lane==1?-up:lane==2?0.:lane==3?n:up;
        float3 key=lane==4?-z:lane==5?float3(.8,0.,.6):z;
        float a=mjStripReflection(n,t,z,key);
        return float4(a,a,a,1.);
    }
    if(p.y<64.){
        float2 coord=float2(lane==6?-1.:1.,lane==1?0.:-1.75);
        float3 lamp=lane>=6?float3(.8,0,.6):z;
        if(lane==4)c=float3(.90,.76,.76);
        return float4(mjBounceSkin(c,coord,lamp,lane==2?0.:1.,lane==3?1.:0.,power),1.);
    }
    // Additional strips leave the original bounce test at y=96 intact.
    if(p.y>=68. && p.y<88.){
        float2 xy=float2(lane==2||lane==3?-1.4:1.4,-.55);
        float3 key=lane==3?float3(-1.,0.,0.):lane>=5?z:float3(1.,0.,0.);
        float3 value=lane==7?.12:.87;
        return float4(mjPortraitPlane(value,xy,key,lane==6?1.:0.,lane==4?0.:1.,lane>=5?1.:0.,power),1.);
    }
    if(p.y>=105. && p.y<125.){
        float3 axis=lane==2?z:float3(.8,0.,.6);
        float3 dye=lane==4?float3(1.,.14,.51):.94;
        float3 value=lane==7?.09:.916;
        float3 lamp=lane==3?-axis:axis;
        return float4(mjPaleFibreBand(value,dye,axis,z,lamp,lane==5?0.:1.,lane==6?1.:0.,1.,power),1.);
    }
    if(p.y<128.){
        float3 lamp=lane==2?-z:lane==3?float3(1.,0.,0.):z;
        return float4(mjBounceStrand(c,z,z,lamp,lane==1?0.:1.,power),1.);
    }
    // Bands between the existing cloth samples. Probe the full material,
    // including a reflection smaller than one output pixel.
    if(p.y>=130.&&p.y<148.){
        float2 xy=lane==2?float2(-.205,-.176):lane==3?float2(.38,.122):float2(-.38,.122);
        float2 w=lane==4?1.:0.;
        float beam=mjGlazeReflection(xy,w,lane==5?0.:1.);
        return float4(mjEnamel(float3(.76,.34,.59),beam,lane==6?0.:1.,lane==0?0.:1.),1.);
    }
    if(p.y>=164.&&p.y<184.){
        float3 paint=lane==3?float3(.94,.3,.7):.96;
        float3 value=lane==7?.08:float3(.969,.970,.994);
        float3 silk=mjSilkShoulder(value,paint,lane==2?.08:lane==4?-.08:lane==5?.11:0.,
                                   1.,lane==5?0.:1.,power);
        // The shoulder can be less than a code step. Read the signed
        // residual at high gain as well as the display-space colour.
        if(p.y>=176.)return float4(.5+32.*(silk-value),1.);
        return float4(silk,1.);
    }
    if(p.y>=192.&&p.y<215.){
        float3 face=lane==5?.09:float3(.945,.917,.933);
        float3 base=lane==4?.95:float3(.96,.70,.76);
        float2 coord=float2(lane==2?-1.06:1.06,lane==7?-1.8:-.465);
        float3 key=float3(lane==2||lane==3?-.43:.43,0.,.9028);
        return float4(mjPigmentLight(face,base,coord,key,lane==6?1.:0.,power),1.);
    }
    if(p.y>=232.&&p.y<256.){
        float3 paint=lane==1?.22:lane==2?float3(1.,.38,.8):.94;
        return float4(mjClothBounce(lane==7?.08:.78,paint,lane==4?-1.:1.,lane==5?0.:1.,power),1.);
    }
    if(p.y<192.){
        float3 pos=lane==1?0.:lane==2?up*(-.6):lane==3?float3(.3,-.157,0.):up*(-.157);
        return float4(mjBounceCloth(.11,.12,pos,up,z,lane==5?-z:z,power),1.);
    }
    if(lane>=3){
        float3 p0=lane==3?up*(-.20):lane==4?up*(-.12):lane==5?float3(.24,-.12,0.):up*(-.134);
        return float4(mjStudioCollar(.15,lane==7?.85:.10,p0,up,z,z,power),1.);
    }
    return float4(mjBounceCloth(.71,lane==1?float3(1.,.36,.52):1.,0.,up,z,z,power),1.);
}

cbuffer Params:register(b0){float4 settings;}
Texture2D<float4> source:register(t0);
float4 vsEdge(float3 p:POSITION):SV_Position{
    float2 offset=mjInkTap(1.,settings.x,uint(settings.y))*float2(2./512.,2./256.);
    return float4(p.xy+offset,p.z+.00001*settings.x,1.);
}
float4 psEdge():SV_Target{
    return settings.x>0.?float4(1.,0.,0.,1.):float4(0.,1.,0.,1.);
}
float4 psRead(float4 p:SV_Position):SV_Target{
    int2 q=int2(p.xy);
    if(settings.z==1.)return source.Load(int3(q,0));
    // Average the complete footprint. A single centre lookup lands on
    // the left boundary of the translated quad at x=125.75.
    q*=2;
    return .25*(source.Load(int3(q,0))+source.Load(int3(q+int2(1,0),0))
               +source.Load(int3(q+int2(0,1),0))+source.Load(int3(q+1,0)));
}
