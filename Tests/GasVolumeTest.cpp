#include "Physics/GasVolume.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
using F=ge::physics::GasVolume;
using G=F::Gas;
using V=F::V;
using I=F::I;
using S=F::Setup;
using Edge=F::Edge;
double norm(V a){return std::sqrt(dot(a,a));}
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
void close(double a,double b,double tol,const char* message){check(std::abs(a-b)<tol,message);}
template<class Fn>void rejects(Fn fn){
    try{fn();}catch(const std::exception&){return;}throw std::runtime_error("accepted bad data");
}
void budget(const F& f){
    const auto t=f.total(),e=f.residual();
    check(std::abs(e.mass)/t.mass<1e-10&&norm(e.momentum)/std::sqrt(t.mass*t.energy)<1e-10&&
        std::abs(e.energy)/t.energy<1e-10,"volume conservation");
}
void run(F& f,double stop){
    while(stop-f.stats().time>1e-14){
        f.step(stop-f.stats().time);check(f.stats().courant<=.6,"volume Courant");
    }
    budget(f);
}
double exact(double v){
    constexpr double a=1.1832159566199232;
    if(v<=-a)return 1.;
    if(v<-.07027281256)return std::pow((2.-.4*v/a)/2.4,5.);
    if(v<.92745262005)return .42631942818;
    return v<1.75215573203?.26557371171:.125;
}
double tube(int k,int n){
    I cells{4,4,4};cells[k]=n;
    int stride=k==0?1:k==1?cells[0]:cells[0]*cells[1];
    std::vector<G> init(n*16);
    for(int i=0;i<n*16;i++)init[i]=(i/stride)%n<n/2?G{1.,{},1.}:G{.125,{},.1};
    F f({cells,1./n,init.front(),Edge::sealed},init);run(f,.2);
    I q{1,1,1};double err=0;int shock=0;
    for(int i=0;i<n;i++){
        q[k]=i;auto a=f.gas(q);const double u=k==0?a.v.x:k==1?a.v.y:a.v.z;
        close(dot(a.v,a.v),u*u,1e-12,"spurious transverse velocity");
        if(a.p>.2)shock=i+1;
        if(i==n/2)close(a.p,.303130178,.007,"plateau");
        err+=std::abs(a.rho-exact(((i+.5)/n-.5)/.2))/n;
    }
    close(double(shock)/n,.850431146,2./n,"shock position");check(err<.014,"tube density");
    std::cout<<"Sod "<<"XYZ"[k]<<" N "<<n<<" density L1 "<<err<<" shock "<<double(shock)/n<<'\n';
    return err;
}
void shear(){
    constexpr double pi=std::numbers::pi,mu=.075,t=.055;
    constexpr int n=32;
    const double dx=1./n;
    std::vector<G> input(16*n);
    for(int i=0;i<16*n;i++)input[i]={1.,{.005*std::cos(2*pi*((i/4)%n+.5)/n),0.,0.},1.};
    S params{{4,n,4},dx,input.front(),Edge::periodic,{},mu};
    F f(params,input);run(f,t);
    const double ratio=f.gas({0,0,0}).v.x/input.front().v.x;
    const double analytic=std::exp(-4*pi*pi*mu*t);
    close(ratio,analytic,.001,"shear decay");
    params.mu=0.;F noViscosity(params,input);run(noViscosity,t);
    close(noViscosity.gas({0,0,0}).v.x,input.front().v.x,1.e-12,"inviscid contact");
    std::cout<<"PASS periodic shear amplitude "<<ratio<<" reference "<<analytic<<'\n';
}
void heated(){
    const G still{1.,{},287.05287*300.};
    std::vector<uint8_t> mask(512);mask[(4*8+4)*8+4]=1;
    S s{{8,8,8},.125,still,Edge::sealed,{},0.,2.,350.};
    F f(s,{},mask);f.step(1e-10);
    const double expected=6*2*s.conductivity*(300.-s.wallKelvin)*s.dx;
    close(f.stats().last.watts,expected,.0001,"wall heat sign or magnitude");
    const double energy=f.total().energy;
    run(f,.001);
    check(f.total().energy>energy&&f.stats().integrated.watts<0.,"missing heat exchange");
    check(F::temperature(f.gas({3,4,4}))>300.,"cold cell failed to warm");
    const auto recovered=f.residual();
    std::cout<<"PASS hot wall initial W "<<expected<<" heat delivered J "<<-f.stats().integrated.watts
             <<" budget J "<<recovered.energy<<'\n';
}
int main()try{
    const double err=tube(0,96);
    for(int k:{1,2})close(tube(k,96),err,1e-12,"axis rotation");
    check(tube(2,192)<.8*err,"resolution convergence");
    shear();heated();
    const int n=32;
    S s{{n,n,n},.15,{1.225,{},101325.},Edge::ground,{2.4,2.4,2.4}};
    std::vector<uint8_t> m(n*n*n);
    for(int z=12;z<20;z++)for(int y=0;y<8;y++)for(int x=12;x<20;x++)m[(z*n+y)*n+x]=1;
    F quiet(s,{},m);quiet.step(.001);budget(quiet);
    check(norm(quiet.stats().last.force())<1.e-7,"floor contact creates static load");
    s.air.v={20,0,0};s.mu=.000018;s.conductivity=.026;
    F serial(s,{},m);s.parallel=false;F one(s,{},m);
    for(int i=0;i<7;i++){serial.step(.01);one.step(.01);}
    budget(serial);budget(one);
    check(serial.stats().integrated.force()==one.stats().integrated.force(),"parallel drift");
    for(int z=0;z<n;z++)for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(!one.solid({x,y,z})){
        const auto a=serial.gas({x,y,z}),b=one.gas({x,y,z});
        check(a.rho==b.rho&&a.v==b.v&&a.p==b.p,"parallel state drift");
    }
    auto load=one.stats().last;
    check(load.pressure.x>0.&&load.viscous.x>0.&&load.torque.z>0.,"load sign");
    check(std::abs(load.force().z)<.000001,"mirror force");
    std::cout<<"PASS grounded body pressure "<<load.pressure.x<<" viscous "<<load.viscous.x
             <<" N, moment "<<load.torque.z<<" Nm, parallel scalar exact\n";
    S shifted=s;shifted.pivot=shifted.pivot+V{0.,.5,0.};F lever(shifted,{},m);
    for(int i=0;i<7;i++)lever.step(.01);
    check(norm(lever.stats().last.torque-load.torque+cross(V{0.,.5,0.},load.force()))<1e-7,"torque pivot");
    auto refined=one.resampled(true);budget(refined);refined.step(.01);budget(refined);
    auto back=refined.resampled(false);budget(back);
    check(back.stats().time==refined.stats().time&&back.stats().integrated.force()==refined.stats().integrated.force(),"transfer");
    auto saved=back.total();
    rejects([&]{back.step(0);});rejects([&]{back.step(NAN);});rejects([&]{back.gas({12,1,12});});
    rejects([&]{back.gas({-1,0,0});});rejects([&]{auto bad=s;bad.mu=-1.;F tmp(bad);});
    rejects([&]{auto bad=s;bad.cells={2048,2048,2048};F tmp(bad);});
    rejects([&]{auto bad=s;bad.air.rho=NAN;F tmp(bad);});
    m[0]=1;rejects([&]{F tmp(s,{},m);});m[0]=0;m[12+12*n*n]=0;
    F unaligned(s,{},m);rejects([&]{unaligned.resampled(false);});
    check(back.total().mass==saved.mass,"failed edit mutation");
    std::cout<<"PASS conservative L2/L3, translated moment reference, invalid inputs and unaligned wall rejection\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
