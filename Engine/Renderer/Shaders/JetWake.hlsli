// Camera-relative, depth-limited optical integration. The driver supplies
// the actual outlet positions, not a billboard attached to the airframe.
struct MjJetOptics { float2 shift; float3 glow; float contrast; };
MjJetOptics mjJets(float3 rd,float depth){
    MjJetOptics fx=(MjJetOptics)0;
    float3 tail=options.xyz;
    float ca=dot(rd,tail);
    float3 side=rd-tail*ca;
    float aa=dot(side,side);
    [loop]for(int j=0;j<(int)(-options.w);++j){
        float3 origin=model[j].xyz;
        float scale=model[j].w;
        float engine=sun[2][j],ab=saturate(-engine);
        float heat=engine<0.?1.:saturate(engine);
        float reach=scale*(10.+6.*heat+3.*ab);
        float3 cross0=origin-tail*dot(origin,tail);
        float start0=dot(origin,tail);
        float t=dot(cross0,side);
        float rad=2.78*scale;
        float disc=t*t-aa*(dot(cross0,cross0)-rad*rad);
        if(disc<=0. && aa>1e-7)continue;
        float d=sqrt(max(0.,disc));
        float a=aa>1e-7?(t-d)/aa:0.,b=aa>1e-7?(t+d)/aa:depth;
        float inv=rcp(abs(ca)<1.e-6?1.e-6:ca);
        float ta=(start0-1.22*scale)*inv,tb=(start0+reach)*inv;
        a=max(max(0.,a),min(ta,tb));b=min(min(depth,b),max(ta,tb));
        if(b<=a)continue;
        float phase=sun[1].x;
        float lengthStep=(b-a)/16.;
        float strength=0.;
        float2 perturb=0.;
        float3 flame=0.;
        [loop]for(int k=0;k<16;++k){
            float q=a+lengthStep*(.5+k);
            float z=(q*ca-start0)/scale;
            float3 radius=(side*q-cross0)/scale;
            float r=length(radius);
            float spread=1.+.105*max(0.,z);
            if(r>spread+.23)continue;
            float2 xy=float2(dot(radius,clip[0].xyz),dot(radius,clip[1].xyz));
            float2 pos=float2(z*.68-phase*10.7+17.*j,xy.y*2.8+xy.x*1.87+phase*1.6);
            float n=noise(pos);
            float h=noise(pos*2.43+float2(phase*4.,xy.x-8.2));
            float f=(n-.5)*.75+(h-.5)*.36;
            float edge=saturate(1.-r/spread+.32*f);
            if(z<0. && ab>.001){
                float radial=saturate(1.-r*r*1.34);
                flame+=float3(1.48,.34,.069)*ab*radial*lengthStep/scale*(1.35+.43*f);
            }
            float mass=edge*smoothstep(-.35,.35,z)*(1.-smoothstep(3.,reach/scale,z))*lengthStep/scale;
            float weight=mass*(.28+1.42*saturate(r/spread));
            strength+=weight;
            perturb+=float2(h-.5,n-.5)*weight;
            if(ab>.001 && z>=0. && z<11.){
                float cell=cos(3.58*z-.063*z*z+.26*f);
                float tube=.787-.045*max(z,0.)+.075*cell+.163*f;
                float core=saturate(1.-r/max(.12,tube));
                float sheath=saturate(1.-abs(r-tube)*3.4);
                float tailFade=1.-smoothstep(.6+ab*1.9,3.5+ab*7.4,z-.96*f);
                float base=exp(-max(z,0.)*1.27);
                float white=core*core*pow(saturate(.5+.5*cell),4.)*2.15;
                float3 colour=float3(1.65,.28,.046)*(core+.13*sheath)*(.49+.68*n)+
                    float3(.32,.16,.66)*sheath*.21+float3(1.5,.75,.29)*(white+1.27*base*core);
                flame+=colour*ab*tailFade*lengthStep/scale;
            }
        }
        float intensity=saturate(strength*1.2)*(.38+.62*heat);
        float2 shearUV=float2(dot(rd,clip[0].xyz),dot(rd,clip[1].xyz))*max(1.,.5*(a+b)/scale);
        float2 shearFlow=shearUV*10.3+float2(phase*4.9,phase*2.2);
        float2 turbulent=float2(noise(shearFlow),noise(shearFlow*1.68+17.2))-.5;
        float2 shimmer=perturb/max(.6,strength)+.31*turbulent;
        float angle=scale/max(scale,.5*(a+b));
        float amp=intensity*min(.018,angle*.55);
        fx.shift+=shimmer*amp*float2(clip[1].w/clip[0].w,1.);
        fx.contrast+=intensity*(.16*shimmer.x+.14*shimmer.y);
        fx.glow+=flame*.255;
    }
    return fx;
}
