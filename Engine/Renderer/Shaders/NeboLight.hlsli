// MAJOTO / NEBO. Linear radiance until the common display transform.
// World coordinates in metres. No temporal dithering or screen-space grain.
#ifndef MJ_NEBO_LIGHT
#define MJ_NEBO_LIGHT
#include "Solar.hlsli"
float3 mjFilm(float3 c){
    c=max(0.,c)*1.04;
    c=mul(float3x3(1.04,.006,0,0,1.02,.004,.017,.003,.997),c);
    float y=dot(c,float3(.22,.71,.07));
    c=lerp(y.xxx,c,.86);
    c=c*(2.51*c+.03)/(c*(2.43*c+.59)+.14);
    c=pow(saturate(c),.48);
    c=lerp(float3(.013,.027,.043),float3(1.,.983,.937),c);
    return saturate(c+float3(-.014,.003,.017)*(1.-saturate(y*3.)));
}
float mjCloud(){
    return saturate(model[3].z)*(1.-.83*smoothstep(1650.,3800.,eye.y));
}
float3 mjKey(){
    float cover=mjCloud();
    return lerp(float3(1.44,1.2,.88),float3(.22,.24,.25),cover);
}
float3 mjDome(float3 d,float blur){
    float cloud=mjCloud();
    float mu=saturate(dot(d,light.xyz));
    float haze=exp(-abs(d.y)*4.5);
    float3 zenith=lerp(float3(.033,.104,.21),float3(.046,.075,.119),cloud);
    float3 edge=lerp(float3(.49,.61,.76),float3(.29,.355,.45),cloud);
    float3 c=lerp(zenith,edge,haze);
    c*=lerp(1.,float3(.57,.76,.95),smoothstep(1500.,9500.,eye.y)*smoothstep(0.,.21,d.y));
    c+=float3(.47,.20,.064)*haze*(.056+.37*mu*mu)*(1.-.8*cloud);
    c+=float3(1.,.85,.64)*(1.-.93*cloud)*(.32*pow(mu,9.)+1.2*pow(mu,220./(1.+blur*6.))/(1.+blur*6.));
    return c;
}
float3 mjSkyBounce(float3 n){
    return lerp(float3(.108,.10,.093),float3(.48,.568,.665),saturate(.49+.51*n.y))*(1.-.32*mjCloud());
}
float3 mjEnvironment(float3 d,float rough){
    float width=.04+.31*rough*rough;
    float3 below=lerp(float3(.046,.058,.067),float3(.18,.176,.15),saturate(1.+d.y));
    return lerp(below,mjDome(d,rough),smoothstep(-width,width,d.y));
}
// Band-limited layers. Retain the mean when the footprint exceeds the octave.
float mjLayers(float2 p,float size){
    float f=.5;
    [unroll]for(int k=0;k<5;++k){
        float w=1.-smoothstep(.22,.95,size);
        precise float a=noise(p);
        f+=(a-.5)*w*(.53*exp2(-k));
        p=mul(float2x2(1.66,-1.1,1.1,1.66),p)+3.8;
        size*=2.;
    }
    return f;
}
float2 mjDeckUV(float3 d){
    return d.xz/max(.045,d.y+.055)*1.28+eye.xz*.00038+float2(4.3,2.7);
}
float3 mjDeckField(float2 p,float size,float cloud){
    float sheet=mjLayers(p*.76,size*.76);
    float body=mjLayers(p*2.63+sheet*.74,size*2.63);
    float thin=mjLayers(p*float2(.9,3.2)+float2(.35,4.8),size*2.4);
    return float3(sheet+.36*body+.14*thin+.32*cloud,body,thin);
}
// The unresolved upper deck has one optical column across the solar disc.
// Its footprint depends on the disc, not viewport size or the camera's FOV.
float mjDeckBeam(){
    float size=.00465*1.28/max(.045,light.y+.055);
    float3 field=mjDeckField(mjDeckUV(light.xyz),size,mjCloud());
    float fade=smoothstep(.004,.14,light.y);
    return mjSolarBeam(light.y,fade*smoothstep(.67,1.27,field.x),fade*smoothstep(.58,.88,field.z));
}
float3 mjSkyRadiance(float3 d,float beam){
    float cloud=mjCloud();
    float mu=saturate(dot(d,light.xyz));
    float3 c=mjDome(d,0.);
    float2 p=mjDeckUV(d);
    float3 field=mjDeckField(p,max(length(ddx(p)),length(ddy(p))),cloud);
    float f=field.x,body=field.y,thin=field.z;
    float density=smoothstep(.788,1.035,f);
    float silver=(1.-density)*smoothstep(.65,.97,f)*(.36+pow(mu,9.));
    float3 shadow=lerp(float3(.4,.455,.52),float3(.089,.124,.165),cloud);
    float3 vapor=lerp(float3(.85,.874,.91),shadow,saturate(density*.84+cloud*.22-.42*(body-.5)));
    vapor+=float3(1.,.87,.69)*(.79*silver+pow(mu,5.)*.35)*(1.-.62*cloud);
    vapor+=.21*(thin-.5)+.24*(body-.5);
    float nearHorizon=smoothstep(.004,.14,d.y);
    c=lerp(c,max(.02,vapor),density*nearHorizon);
    c=lerp(c,float3(.71,.72,.75),smoothstep(.58,.88,thin)*nearHorizon*.23);
    // Finite low clouds still intercept this radiance in mjAirVolume.
    float radius=length(d-light.xyz);
    [branch]if(radius<.075)
        c+=float3(13.,10.,6.)*(1.-.93*cloud)*beam*mjSolarProfile(radius);
    return c;
}
float3 mjSkyRadiance(float3 d){
    return mjSkyRadiance(d,mjDeckBeam());
}
// Integrate a finite bank between the camera and the first opaque hit.
// The same density field is visible from the ground and from above the deck.
// A fixed quadrature rule avoids stochastic crawl during slow pans.
float mjAirNoise(float3 p){
    float layer=floor(p.y);
    float height=frac(p.y);height=height*height*(3.-2.*height);
    float2 s=p.xz+float2(23.,41.)*layer;
    // Adjacent cells must evaluate the same lattice corner identically.
    // Prevent reassociation of frac/hash during DXIL contraction.
    precise float a=noise(s);
    precise float b=noise(s+float2(23.,41.));
    return lerp(a,b,height);
}
float3 mjAirVolume(float3 background,float3 ray,float distanceToHit){
    if(model[3].z<=0.)return background;
    float floorY=1480.,ceiling=3270.;
    float y=eye.y;
    float invY=rcp(abs(ray.y)<.00001?(ray.y<0.?-.00001:.00001):ray.y);
    float2 slab=(float2(floorY,ceiling)-y)*invY;
    float enter=max(0.,min(slab.x,slab.y)),leave=min(min(distanceToHit,65000.),max(slab.x,slab.y));
    [branch]if(leave<=enter||enter>62000.)return background;
    float cover=saturate(model[3].z);
    float stepSize=min(1110.,(leave-enter)/10.);
    float silver=pow(saturate(dot(ray,light.xyz)),5.);
    float3 glow=0.;
    float trans=1.;
    float3 key=lerp(float3(1.16,1.02,.85),float3(.80,.845,.9),cover);
    [loop]for(int j=0;j<10;++j){
        float along=enter+(j+.5)*stepSize;
        float3 w=eye.xyz+ray*along;
        float height=saturate((w.y-floorY)/(ceiling-floorY));
        float layer=smoothstep(.0,.17,height)*(1.-smoothstep(.54,1.,height));
        float3 p=w*float3(.00031,.00079,.00035)+float3(3.73,1.71,-2.16);
        float wide=mjAirNoise(p);
        float detail=mjAirNoise(p*2.92+.47*wide);
        float field=wide*.54+detail*.26+.14*mjAirNoise(p*8.+.58*detail)+.06*mjAirNoise(p*22.+.4*wide);
        float density=saturate((field-.539+.174*cover)*5.35)*layer;
        [branch]if(density>.001){
            float facing=saturate(.59+2.1*(wide-mjAirNoise(p+light.xyz*.21)));
            float3 body=lerp(float3(.092,.128,.18),float3(.58,.655,.743),height);
            body*=1.-.44*cover;
            body+=key*(facing*(.32+.6*silver)+.16*silver)*(1.-.56*cover);
            float alpha=1.-exp(-density*stepSize*.0035);
            glow+=trans*alpha*body;
            trans*=1.-alpha;
            if(trans<.018)break;
        }
    }
    float visibility=(1.-smoothstep(21500.,62000.,enter))*.96;
    return lerp(background,glow+trans*background,visibility);
}
float3 mjMist(float3 c,float3 d,float range){
    float coeff=min(.00145,tint.y*1.42);
    float amount=1.-exp(-max(0.,range-9.)*coeff*(.81+mjCloud()*.42));
    float3 background=lerp(c,mjDome(d,.35)*.88,amount);
    return mjAirVolume(background,d,range);
}
float3 mjSurfaceWithBeam(float3 base,float3 n,float3 v,float rough,float metal,float vis,float ao,float openSky,float range,float beam){
    float3 h=normalize(v+light.xyz+float3(0,.00001,0));
    float nv=max(.035,saturate(dot(n,v))),nl=saturate(dot(n,light.xyz));
    float nh=saturate(dot(n,h)),vh=saturate(dot(v,h));
    float3 f0=lerp(.041,base,metal);
    float3 F=f0+(1.-f0)*pow(1.-nv,5.);
    float a2=pow(rough,4.),den=nh*nh*(a2-1.)+1.;
    float D=a2/(3.14159*den*den+.00003);
    float k=(rough+1.)*(rough+1.)*.125;
    float G=.25/(max(.045,nv*(1.-k)+k)*(nl*(1.-k)+k));
    float3 shine=D*G*(f0+(1.-f0)*pow(1.-vh,5.));
    float3 diff=base*(1.-metal)*(1.-F);
    float3 env=mjEnvironment(reflect(-v,n),rough);
    float3 c=diff*mjSkyBounce(n)*ao*ao+env*F*(1.-rough*.74)*ao*openSky;
    c+=mjKey()*vis*nl*(diff*.82+shine*beam);
    return mjMist(c,-v,range);
}
float3 mjSurface(float3 base,float3 n,float3 v,float rough,float metal,float vis,float ao,float openSky,float range){
    return mjSurfaceWithBeam(base,n,v,rough,metal,vis,ao,openSky,range,1.);
}
#endif
