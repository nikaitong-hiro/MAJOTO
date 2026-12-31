#include "Physics/TrackContact.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using T=ge::physics::TrackContact<2>;
void check(bool ok,const char* msg){if(!ok)throw std::runtime_error(msg);}
int main()try{
    T::Spec spec{2500.,4400.,180.};
    T::Material mat{.8,.54,.26,.62,.018};
    T::Patches contact{};
    for(int i=0;i<4;++i)contact[i]={i<2?-.95:.95,i%2?1.:-1.,6131.25,mat};
    for(int i=-8;i<=8;++i)for(int j=-9;j<=9;++j){
        double f=0.;
        auto v=T::reaction(contact[0],i*.1,j*.1,f);
        check(f<=1.&&f>=0.&&std::hypot(v.forward/.8,v.right/.54)<=6131.25001,"ellipse");
        check(v.forward*i-v.right*j>=0.,"friction generation");
    }
    T::Motion v{6.,.9,.4,{7.,2.}};
    auto energy=[&](){return .5*(spec.mass*(v.forward*v.forward+v.right*v.right)+spec.yawInertia*v.yaw*v.yaw+
                        spec.beltInertia*(v.belt[0]*v.belt[0]+v.belt[1]*v.belt[1]));};
    const double initial=energy();
    double heat=0.;
    // 6 kN brake on chassis plus belt inertia takes longer than 2.5 s.
    for(int k=0;k<600;k++){
        const auto before=energy();
        auto q=T::advance(spec,contact,v,{{0.,0.},3000.},{},1./120.);
        check(q.heat>=0.&&q.brakeLoss>=0.&&q.rollingLoss>=0.&&energy()<=before+1.e-6,"passive decay");
        heat+=q.heat;
        if(k==299)std::cout<<"residual after 2.5 s "<<energy()<<" J, forward "<<v.forward<<" m/s\n";
    }
    check(energy()<1.e-4&&heat>0.,"rest");
    std::cout<<"passive braking J "<<initial<<" to "<<energy()<<" slip work J "<<heat<<"\n";
    auto run=[&](bool mirror){
        T::Motion a{};
        for(int i=0;i<160;i++)T::advance(spec,contact,a,{{mirror?-4300.:4300.,mirror?4300.:-4300.},0.},{},1./120.);
        return a;
    };
    auto a=run(false),b=run(true);
    check(a.yaw>0.&&std::abs(a.yaw+b.yaw)<1.e-8&&a.belt[0]>0.&&a.belt[1]<0.,"pivot symmetry");
    v={};
    for(auto& p:contact)p.normal=0.;
    auto r=T::advance(spec,contact,v,{{200.,300.},0.},{},.01);
    check(r.heat==0.&&v.forward==0.&&v.yaw==0.&&v.belt[0]>0.,"free belt");
    v={};T::advance(spec,contact,v,{}, {0.,100.,240.},.01);
    check(v.right>0.&&v.yaw>0.,"free wrench");
    // Without ground forces a side brake can only take energy from its own belt.
    for(int side:{0,1})for(double direction:{-1.,1.}){
        T::Control brake{};
        brake.sideBrake[side]=3000.;
        v={};v.belt={direction*.05,direction*.05};
        const double before=energy();
        auto stopped=T::advance(spec,contact,v,brake,{},.01);
        check(v.belt[side]==0. && v.belt[1-side]==direction*.05,"independent brake");
        check(std::abs(before-energy()-stopped.brakeLoss)<1.e-9,"side brake energy");
        auto idle=T::advance(spec,contact,v,brake,{},.01);
        check(v.belt[side]==0. && idle.brakeLoss==0.,"side brake reversal");
    }
    for(double force:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        T::Control brake{};brake.sideBrake[0]=force;
        bool rejected=false;
        try{T::advance(spec,contact,v,brake,{},.01);}catch(const std::invalid_argument&){rejected=true;}
        check(rejected,"invalid side brake");
    }
    std::cout<<"PASS passive side braking, left/right, both directions, no reversal, invalid inputs\n";
    contact[0].normal=-1.;
    bool bad=false;
    try{T::advance(spec,contact,v,{},{},.01);}catch(const std::invalid_argument&){bad=true;}
    check(bad,"invalid load");
    std::cout<<"PASS elliptic limit, passive loss, turn symmetry, airborne belt and external yaw\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
