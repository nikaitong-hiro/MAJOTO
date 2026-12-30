#include "Physics/AirMotion.hpp"
#include <iostream>
#include <limits>
#include <source_location>
#include <string>

using namespace ge::physics;
using ge::math::Vec3;
using ge::math::length;
using M=AirMotion;
void check(bool ok,std::source_location w=std::source_location::current()){
    if(!ok)throw std::runtime_error("AirMotion check "+std::to_string(w.line()));
}
int main()try{
    constexpr M::Profile body{.055,{.46,.47,.58,.66,.62,.5,.38,.34}};
    const auto a=AmbientAir::at(0.);
    check(std::abs(a.density-1.225)<1.e-5&&AmbientAir::at(7000.).density<a.density);
    const Vec3 velocity{16.,-28.,51.},wind{-3.,0.,4.},delta{13.,-4.,22.};
    const auto load=M::sample(body,velocity,{a,wind});
    const auto shifted=M::sample(body,velocity+delta,{a,wind+delta});
    check(load.acceleration==shifted.acceleration&&load.mach==shifted.mach);
    check(length(M::sample(body,velocity,{{0.,a.sound},wind}).acceleration)==0.);
    check(length(M::sample(body,wind,{a,wind}).acceleration)==0.);
    check(std::abs(body.coefficient(.95)-.62)<1.e-10);
    check(body.coefficient(8.)==body.cd.back());
    check(std::abs(length(load.acceleration)-body.areaPerMass*load.dynamicPressure*load.coefficient)<1.e-10);
    for(double invalid:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        bool rejected=false;
        try{M::sample(body,velocity,{{invalid,a.sound},wind});}catch(const std::invalid_argument&){rejected=true;}
        check(rejected);
    }
    {
        // Accelerating from rest in moving air increases ground speed.
        M::Profile sphere{.01,{1.,1.,1.,1.,1.,1.,1.,1.}};
        M::State s{};
        auto field=[](auto,double){return M::Flow{{1.,340.},{100.,0.,0.}};};
        auto zero=[](auto,double){return Vec3{};};
        double sum=0.,step=-1.;
        for(int i=0;i<120;++i){
            s=M::step(sphere,s,i/120.,1./120.,field,zero,&step);
            check(step>0.);sum+=step;
        }
        check(std::abs(sum-100./3.)<1.e-7&&std::abs(sum-s.v.x)<1.e-9);
        sphere.areaPerMass=0.;
        M::step(sphere,s,1.,.025,field,zero,&step);check(step==0.);
        sphere.areaPerMass=-1.;
        bool bad=false;
        try{M::sample(sphere,velocity,{a,wind});}catch(const std::invalid_argument&){bad=true;}
        check(bad);
    }
    {
        const auto wet=AmbientAir::mixture(101325.,305.15,3100.);
        const auto warm=AmbientAir::mixture(101325.,305.15);
        check(wet.density<warm.density&&warm.density<a.density&&wet.sound>warm.sound);
        check(warm.viscosity()>a.viscosity()&&std::abs(AmbientAir::mixture(1.e5,273.15).viscosity()-1.716e-5)<1.e-15);
        check(std::abs(AmbientAir::mixture(a.pressure,a.kelvin).density-a.density)<1.e-12);
        for(double e:{-1.,101325.,std::numeric_limits<double>::quiet_NaN()}){
            bool caught=false;try{(void)AmbientAir::mixture(101325.,300.,e);}catch(const std::invalid_argument&){caught=true;}
            check(caught);
        }
        auto p=body;p.characteristicM=.15;p.relative={1.3,1.1,1.,.85};
        check(std::abs(p.correction(10000.)-1.2)<1.e-14&&p.correction(1.e10)==.85);
        const auto sample=M::sample(p,{10.,0.,0.},{wet,{}});
        check(std::abs(sample.reynolds-wet.density*1.5/wet.viscosity())<1.e-10&&sample.dissipation>0.);
        const M::Flow calm{{1.,340.},{}};
        auto panel=[&](Vec3 n){return M::panel(n,{0,1,0},{10.,0.,0.},{},calm,1.,.01);};
        const auto face=panel({2.,0,0}),edge=panel({0.,2.,0});
        check(face.force.x==-100.&&face.torque.z==100.&&face.dissipatedW==1000.);
        check(edge.force.x==-1.&&panel({-2.,0,0}).force==face.force);
        const auto angular=M::panel({0,1,0},{2.,0,0},{},{0,0,3.},calm,1.,0.);
        check(angular.torque.z==-36.&&angular.dissipatedW==108.);
        for(int i=0;i<100;++i){
            const Vec3 arm{.3,.6,-.12},w{-.1,.42,.2},v{2.,-.1,.6},n{std::cos(i),std::sin(i),.4};
            auto f=M::panel(n,arm,v,w,calm,1.1,.03);
            check(f.dissipatedW>=0.&&std::abs(ge::math::dot(f.force,v)+ge::math::dot(f.torque,w)+f.dissipatedW)<1.e-12);
        }
        std::cout<<"PASS mixture / Re / rotated panel / torque / relative power\n";
        auto coast=[&](Vec3 windSpeed){
            M::State s{{},{5.,0.,0.}};M::Audit sum{};
            for(int i=0;i<240;++i){
                M::Audit d;
                s=M::step(p,s,i/240.,1./240.,[&](Vec3,double){return M::Flow{wet,windSpeed};},
                    [](auto,double){return Vec3{};},nullptr,&d);
                sum.loss+=d.loss;sum.work+=d.work;sum.impulse=sum.impulse+d.impulse;
            }
            check(std::abs(.5*(ge::math::dot(s.v,s.v)-25.)-sum.work)<1.e-8);
            check(std::abs(sum.work+sum.loss-ge::math::dot(sum.impulse,windSpeed))<1.e-8&&sum.loss>0.);
            check(length(s.v-Vec3{5.,0.,0.}-sum.impulse)<1.e-10);
            return sum.work;
        };
        check(coast({})<0.&&coast({20.,0.,0.})>0.);
        std::cout<<"PASS drag impulse / heat / energy gain in moving air\n";
    }
    auto falling=[&](int hz){
        M::State s{{0.,230.,0.},{18.,0.,0.}};
        auto field=[](Vec3 p,double t){return M::Flow{AmbientAir::at(p.y),{.01*p.y,0.,2.*std::sin(t)}};};
        auto g=[](M::State,double){return Vec3{0.,-9.81,0.};};
        for(int i=0;i<6*hz;++i)s=M::step(body,s,i/double(hz),1./hz,field,g);
        return s;
    };
    auto coarse=falling(24),fine=falling(144);
    check(length(coarse.p-fine.p)<1.e-5&&length(coarse.v-fine.v)<1.e-5);
    check(fine.p.y>230.-.5*9.81*36.&&fine.p.y<230.&&fine.v.x<18.);
    std::cout<<"air motion passed, variable field 24/144 Hz position delta="<<length(coarse.p-fine.p)<<" m\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
