#include "Physics/GasFlow.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <cmath>
using F=ge::physics::GasFlow;
using G=F::Gas;
void check(bool b,const char* msg){if(!b)throw std::runtime_error(msg);}
template<class Fn> void rejects(Fn fn){
    try{fn();}catch(const std::exception&){return;}throw std::runtime_error("invalid value accepted");
}
void until(F& f,double t){
    while(f.stats().time<t){f.step(t-f.stats().time);check(f.stats().courant<=.6000001,"CFL");}
}
void budget(const F& f){
    const auto a=f.total(),b=f.residual();
    const double scale=std::sqrt(a.mass*a.energy);
    check(std::abs(b.mass)<1e-10*a.mass&&std::abs(b.x)<1e-10*scale&&
        std::abs(b.y)<1e-10*scale&&std::abs(b.energy)<1e-10*a.energy,"ledger");
}
// Exact self-similar density, standard Sod left (1,0,1), right (.125,0,.1).
double exact(double xi){
    constexpr double c=1.1832159566199232;
    if(xi<=-c)return 1.;
    if(xi<-.07027281256)return std::pow((2.-.4*xi/c)/2.4,5.);
    if(xi<.92745262005)return .42631942818;
    if(xi<1.75215573203)return .26557371171;
    return .125;
}
double sod(int n,bool vertical){
    int x=vertical?4:n,y=vertical?n:4;
    std::vector<G> state(x*y);
    for(int j=0;j<y;j++)for(int i=0;i<x;i++)
        state[j*x+i]=(vertical?j:i)<n/2?G{1,0,0,1}:G{.125,0,0,.1};
    F f(x,y,1./n,F::Edge::sealed,state[0],state);
    until(f,.2);budget(f);
    double err=0;int shock=0;
    for(int i=0;i<n;i++){
        const auto a=vertical?f.gas(1,i):f.gas(i,1);
        err+=std::abs(a.rho-exact(((i+.5)/n-.5)/.2))/n;
        if(a.p>.2)shock=i;
        check(a.rho>0.&&a.p>0.&&std::abs(vertical?a.u:a.v)<1e-12,"Sod transverse");
    }
    auto mid=vertical?f.gas(2,n/2):f.gas(n/2,2);
    std::cout<<"Sod n "<<n<<" vertical "<<vertical<<" L1 rho "<<err<<" p* "<<mid.p<<" shock "<<double(shock+1)/n<<'\n';
    check(std::abs(mid.p-.303130178)<.009&&std::abs((shock+1.)/n-.850431146)<2.5/n&&err<.02,"Sod mismatch");
    return err;
}
int main()try{
    const G ambient{1.225,0.,0.,101325.};
    const double c=F::sound(ambient);
    G in=ambient;in.u=2*c;
    std::vector<G> shock(160*4,in);
    for(int i=0;i<640;i++)if(i%160>=80)
        shock[i]={in.rho*8./3.,in.u*3./8.,0.,4.5*in.p};
    F duct(160,4,.1,F::Edge::duct,in,shock);
    until(duct,.006);budget(duct);
    int pos=0;
    for(int x=0;x<160;x++)if(duct.gas(x,2).p<2.75*in.p)pos=x;
    const auto down=duct.gas(130,2);
    check(std::abs(pos-79)<3&&std::abs(down.p/in.p-4.5)<.01&&
        std::abs(F::mach(down)-1./std::sqrt(3.))<.001,"normal shock");
    std::cout<<"PASS M2 stationary shock pressure ratio "<<down.p/in.p<<" downstream Mach "<<F::mach(down)<<" location "<<pos+1<<'\n';
    const auto lo=sod(128,false),hi=sod(256,false);
    check(hi<lo*.83&&std::abs(sod(128,true)-lo)<1e-12,"resolution and symmetry");
    F uniform(48,24,.2,F::Edge::exterior,in);until(uniform,.003);budget(uniform);
    check(std::abs(uniform.gas(1,1).p/in.p-1.)<1e-12,"freestream");
    std::vector<std::uint8_t> mask(96*48);
    for(int j=0;j<48;j++)for(int i=0;i<96;i++)mask[j*96+i]=std::hypot(i-36.5,j-23.5)<6.;
    F quiet(96,48,.2,F::Edge::exterior,ambient,{},mask);
    until(quiet,.001);budget(quiet);
    check(std::abs(quiet.stats().forceX)<1e-7&&std::abs(quiet.stats().forceY)<1e-7,"zero wind");
    F body(96,48,.2,F::Edge::exterior,in,{},mask);
    const auto before=body.total();until(body,.004);budget(body);
    auto s=body.stats();
    check(s.forceX>0.&&std::abs(s.forceY)<1e-6&&body.gas(29,23).p>in.p*2.,"pressure drag and compressed layer");
    std::cout<<"PASS cylinder Fx "<<s.forceX<<" Fy "<<s.forceY<<" momentum balance "<<body.residual().x<<" energy "<<body.residual().energy<<'\n';
    auto fine=body.resampled(true);
    budget(fine);auto roundtrip=fine.resampled(false);
    check(roundtrip.total().mass==body.total().mass&&s.steps==roundtrip.stats().steps&&s.time==fine.stats().time,"conservative prolongation");
    for(int i=0;i<12;i++)fine.step(.0001);
    budget(fine);auto back=fine.resampled(false);budget(back);
    check(back.stats().bodyImpulse.x==fine.stats().bodyImpulse.x&&back.stats().time==fine.stats().time,"restriction");
    rejects([&]{body.step(-1.);});rejects([&]{body.step(NAN);});rejects([&]{body.gas(36,24);});
    rejects([&]{body.resampled(false);});rejects([&]{body.solid(96,3);});
    rejects([&]{F bad(12,4,.1,F::Edge::sealed,{1,0.,0.,NAN});});
    rejects([&]{F bad(12,4,.1,F::Edge::sealed,ambient,{},mask);});
    mask[0]=1;rejects([&]{F bad(96,48,.2,F::Edge::sealed,ambient,{},mask);});
    check(body.stats().steps==s.steps&&before.mass>0,"rejected operations");
    std::cout<<"PASS uniform, closed, wall, impulse, conservative transfer and invalid requests\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
