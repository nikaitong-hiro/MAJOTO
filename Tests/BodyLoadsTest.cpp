#include "Physics/AircraftMotion.hpp"
#include "Physics/FixedWing.hpp"
#include "Physics/FlightSystems.hpp"
#include "Physics/Thermal.hpp"
#include <iostream>
#include <limits>
using namespace ge::physics;
using namespace ge::physics::mechanics;
void require(bool ok){if(!ok)throw std::runtime_error("mechanics or thermal regression");}
bool near(double x,double y,double eps=1.e-9){return std::abs(x-y)<=eps;}
template<class F>void rejected(F f){try{f();}catch(const std::invalid_argument&){return;}require(false);}
int main()try{
    const BodyMass mass{8.,{2.,3.,4.}};
    Loads loads;auto frame=aircraft::Frame::at({});
    loads.at(frame,{40.,0.,0.},{0.,-2.,0.});
    require(near(loads.bodyNm.z,80.)&&near(loads.worldN.z,-40.));
    auto v=mass.step({},loads,{0.,-9.81,0.},.1);
    require(near(v.velocityWorld.z,-.5)&&near(v.velocityWorld.y,-.981)&&near(v.omegaBody.z,2.));
    loads.at(frame,{40.,0.,0.},{0.,2.,0.});
    require(near(loads.bodyNm.z,0.)&&near(loads.worldN.z,-80.));
    auto turn=aircraft::Frame::at({0.,0.,std::acos(-1.)*.5});
    Loads east;east.at(turn,{40.,0.,0.},{0.,-2.,0.});
    require(near(east.worldN.x,40.)&&near(east.bodyNm.z,80.));
    rejected([&]{(void)BodyMass{0.,mass.axes}.step({},loads,{},1.);});
    rejected([&]{(void)BodyMass{1.,{0.,1.,1.}}.step({},loads,{},1.);});
    rejected([&]{(void)mass.step({},loads,{},-1.);});
    rejected([&]{(void)mass.step({},{ {},{NAN,0.,0.} },{},1.);});
    Motion free{{10.,5.,-9.},{1.,2.,-.4}};
    auto energy=[&](Motion x){return .5*dot(x.omegaBody,mass.axes.momentum(x.omegaBody));};
    auto drift=[&](int hz){
        auto x=free;
        for(int i=0;i<2*hz;++i)x=mass.step(x,{},{},1./hz);
        return std::abs(energy(x)-energy(free));
    };
    double coarse=drift(120),fine=drift(240);
    require(fine<coarse*.35&&fine<.0001);
    std::cout<<"PASS body axes, applied offset, free rotation drift_J "<<coarse<<" "<<fine<<"\n";
#if MAJOTO_HAS_THERMAL
    using namespace ge::physics::thermal;
    CircuitState one,many;
    const CircuitBoundary input{6.,90.,270.,50.};
    auto transfer=advance(one,input,20.);
    require(near(one.lineK,270.+3.*(1.-std::exp(-20./22.))));
    require(near(one.deviceK,293.15+20.*(1.-std::exp(-.5))));
    require(near(transfer.line.storedJ+transfer.line.rejectedJ,120.)&&
            near(transfer.device.storedJ+transfer.device.rejectedJ,1800.));
    for(int i=0;i<2400;++i)advance(many,input,1./120.);
    require(near(many.deviceK,one.deviceK)&&near(many.lineK,one.lineK));
    auto before=many;
    rejected([&]{advance(many,{5.,-1.,280.,10.},1.);});
    rejected([&]{advance(many,{5.,1.e9,280.,10.},1.);});
    require(many.lineK==before.lineK&&many.deviceK==before.deviceK);
    advance(many,{6.,0.,270.,50.},5.);
    require(many.lineK>one.lineK&&many.deviceK<one.deviceK&&many.deviceK>293.15);
    std::cout<<"PASS analytic, split and energy line_K="<<one.lineK<<" device_K="<<one.deviceK<<"\n";
#endif
    return 0;
}catch(std::exception const& e){std::cerr<<e.what()<<"\n";return 1;}
