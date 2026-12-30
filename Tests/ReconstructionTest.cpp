#include "Physics/GasVolume.hpp"
#include <iostream>
#include <iomanip>
#include <cmath>
#include <stdexcept>
#include <numbers>
using F=ge::physics::GasVolume;
using M=F::Reconstruction;
using V=F::V;
using G=F::Gas;
using S=F::Setup;
constexpr double gm=ge::physics::GasFlow::gamma;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
double norm2(V v){return dot(v,v);}
void integrate(F& f,double end){
    while(end>f.stats().time+1.e-14){
        f.step(end-f.stats().time);check(f.stats().courant<=.6,"acoustic CFL");
    }
    const auto r=f.residual();
    const auto t=f.total();
    check(std::abs(r.mass)<1.e-10*t.mass&&std::abs(r.energy)<1.e-10*t.energy&&
          norm2(r.momentum)<1.e-20*t.mass*t.energy,"flow budget");
}
struct Drift { double velocity, pressure, retention; };
// A smooth compact vortex is a steady Euler solution. At unit density,
// dP/dr=v_theta^2/r. Radius R is strictly inside the periodic box.
// The peak speed is 1 at r=R/sqrt(7). Pressure is constant beyond R.
Drift vortex(int n,double mach,M method){
    const double p0=1./(gm*mach*mach),radius=.4,b=std::sqrt(7.)*std::pow(7./6.,3);
    const G base{1.,{},p0};
    S s{{n,n,4},1./n,base,F::Edge::periodic};
    s.reconstruction=method;
    std::vector<G> field;
    for(int z=0;z<4;z++)for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        const double u=((x+.5)/n-.5)/radius,v=((y+.5)/n-.5)/radius;
        const double c=std::max(0.,1.-(u*u+v*v));
        const double q=b*c*c*c;
        field.push_back({1.,{-v*q,u*q,0.},p0-q*q*c/14.});
    }
    F f(s,field);integrate(f,.12);
    double dv=0.,dp=0.,vv=0.,pp=0.,ke=0.;
    int j=0;
    for(int z=0;z<4;z++)for(int y=0;y<n;y++)for(int x=0;x<n;x++){
        auto a=f.gas({x,y,z}),ref=field[j++];
        dv+=norm2(a.v-ref.v);dp+=(a.p-ref.p)*(a.p-ref.p);
        vv+=norm2(ref.v);pp+=(ref.p-p0)*(ref.p-p0);ke+=a.rho*norm2(a.v);
    }
    Drift d{std::sqrt(dv/vv),std::sqrt(dp/pp),ke/vv};
    std::cout<<std::setprecision(9)<<"vortex "<<n<<" "<<mach<<" "<<int(method)
             <<" velocity "<<d.velocity<<" pressure "<<d.pressure<<" retained "<<d.retention<<std::endl;
    return d;
}

// A right-going perturbation should translate by 1/4 of a wavelength.
// A solver that merely damps pressure waves cannot pass this test.
void acoustic(M method){
    constexpr int n=64;
    constexpr double a=1.e-6,k=2.*std::numbers::pi;
    S s{{n,4,4},1./n,{1.,{},1./gm},F::Edge::periodic};s.reconstruction=method;
    std::vector<G> field;
    for(int j=0;j<16*n;j++){
        const double p=a*std::sin(k*((j%n+.5)/n));
        field.push_back({1.+p,{p,0.,0.},1./gm+p});
    }
    F f(s,field);integrate(f,.25);
    double err=0.;
    for(int x=0;x<n;x++){
        const auto g=f.gas({x,2,2});
        const double exact=std::sin(k*((x+.5)/n-.25));
        err+=std::abs((g.p-s.air.p)/a-exact)/n;
    }
    std::cout<<"wave "<<int(method)<<" relative mean error "<<err<<'\n';
    check(err<.015,"acoustic transport");
}
// A weak Gaussian acoustic pulse hits the rigid right wall at t=.35.
// At t=.55 the reflected pressure keeps its sign and velocity reverses.
double reflection(M method,int n){
    constexpr double amp=1.e-6;
    auto bump=[](double dx){return std::exp(-dx*dx/(.06*.06));};
    S s{{n,4,4},1./n,{1.,{},1./gm},F::Edge::sealed};
    s.reconstruction=method;
    std::vector<G> wave;
    for(int i=0;i<16*n;i++){
        const double a=amp*bump((i%n+.5)/n-.65);
        wave.push_back({1.+a,{a,0.,0.},1./gm+a});
    }
    F f(s,wave);integrate(f,.55);
    double expected=0.,err=0.,integral=0.;
    for(int i=0;i<n;i++){
        auto q=f.gas({i,1,2});
        const double a=bump((i+.5)/n-.80);
        expected+=a;
        const double v=q.v.x/amp,p=(q.p-1./gm)/amp;
        err+=.5*(std::abs(a-p)+std::abs(a+v));
        integral+=p;
    }
    std::cout<<"reflection "<<int(method)<<" N "<<n<<" joint L1 "<<err/expected<<" integral "<<integral/expected<<'\n';
    check(std::abs(integral/expected-1.)<1.e-4,"pulse pressure integral");
    return err/expected;
}
void shock(M method){
    constexpr int n=96;
    S s{{n,4,4},1./n,{1.,{},1.},F::Edge::sealed};s.reconstruction=method;
    std::vector<G> field;
    for(int i=0;i<16*n;i++)field.push_back(i%n<n/2?s.air:G{.125,{},.1});
    F f(s,field);integrate(f,.2);
    int front=0;
    double maxP=0.,minP=10.;
    for(int i=0;i<n;i++){
        auto p=f.gas({i,2,1}).p;
        maxP=std::max(p,maxP);minP=std::min(p,minP);
        if(p>.2)front=i+1;
    }
    const double plateau=f.gas({n/2,2,1}).p;
    std::cout<<"tube "<<int(method)<<" position "<<double(front)/n<<" plateau "<<plateau
             <<" min/max "<<minP<<" "<<maxP<<'\n';
    check(std::abs(plateau-.303130178)<.007&&std::abs(double(front)/n-.850431146)<2./n
          &&minP>.098&&maxP<1.01,"shock tube");
}
void contacts(M method){
    S cfg{{8,8,4},.1,{1.,{},1.},F::Edge::periodic};cfg.reconstruction=method;
    std::vector<G> field;
    for(int j=0;j<256;j++)field.push_back(j%8<4?G{.5,{0.,.08,0.},1.}:G{1.,{0.,-.08,0.},1.});
    F f(cfg,field);integrate(f,.1);
    for(int i=0;i<8;i++)check(norm2(f.gas({i,3,1}).v-field[i].v)<1e-22,"tangential contact");
    // Supersonic states must pass through the original solver unchanged.
    for(int i=0;i<256;i++)field[i]={1.,{3.+.02*(i%5),0.,0.},1.};
    F high(cfg,field);cfg.reconstruction=M::standard;F ref(cfg,field);
    integrate(high,.012);integrate(ref,.012);
    for(int i=0;i<8;i++){
        const auto a=high.gas({i,1,1}),b=ref.gas({i,1,1});
        check(a.p==b.p&&a.rho==b.rho&&a.v==b.v,"sonic fallback");
    }
}
void walls(M method){
    S s{{32,24,32},.18,{1.225,{25.,0.,4.},101325.},F::Edge::ground};
    s.reconstruction=method;s.mu=1.8e-5;
    std::vector<std::uint8_t> mask(32*24*32);
    for(int z=11;z<21;z++)for(int y=0;y<7;y++)for(int x=12;x<20;x++)mask[(z*24+y)*32+x]=1;
    F many(s,{},mask);s.parallel=false;F one(s,{},mask);
    integrate(one,.001);integrate(many,.001);
    auto a=many.stats().integrated,b=one.stats().integrated;
    check(a.force()==b.force()&&a.faceAdjust==b.faceAdjust&&a.positiveFaces==b.positiveFaces&&
          a.negativeFaces==b.negativeFaces,"nonrepeatable reductions");
    check(norm2(a.pressure-a.positiveFaces-a.negativeFaces)<1e-20&&a.pressure.x>0.
          &&a.viscous.x>0.&&a.faceAdjust.x>0.,"wall decomposition");
    auto fine=many.resampled(true);
    check(fine.config().reconstruction==method&&fine.stats().integrated.faceAdjust==a.faceAdjust,
          "remesh lost solver");
}
int main()try{
    for(auto method:{M::standard,M::interior,M::mirrored}){
        const auto coarse=reflection(method,64),fine=reflection(method,128);
        check(fine<.15&&fine<.65*coarse,"wall reflection convergence");
        acoustic(method);shock(method);contacts(method);walls(method);
    }
    for(double mach:{.1,.03}){
        Drift last{};
        for(int n:{24,48}){
            auto a=vortex(n,mach,M::standard);
            auto b=vortex(n,mach,M::interior);
            check(b.velocity<.5*a.velocity&&b.pressure<.6*a.pressure&&b.retention>a.retention&&b.retention<=1.,
                "stationary vortex preservation");
            if(n==48)check(b.velocity<.55*last.velocity&&b.pressure<.65*last.pressure,"vortex resolution");
            last=b;
        }
    }
    S invalid{{8,8,8},1.,{1.,{},1.},F::Edge::open};invalid.reconstruction=M(3);
    bool caught=false;
    try{F bad(invalid);}catch(const std::invalid_argument&){caught=true;}
    check(caught,"invalid face mode accepted");
    std::cout<<"PASS low-Mach reconstruction, stationary vortices, acoustic wave, contact, shock and walls\n";
    return 0;
}catch(const std::exception& x){std::cerr<<x.what()<<'\n';return 1;}
