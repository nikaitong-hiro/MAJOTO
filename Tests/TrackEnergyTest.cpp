#include "Physics/TrackEnergy.hpp"
#include "Physics/FreeTurbine.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace ge::physics;
using Contact=TrackContact<2>;
static void require(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
template<class F> static void rejects(F fn){
    try{fn();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("expected invalid argument");
}
int main()try{
    static_assert(MAJOTO_HAS_TRACKENERGY);
    Contact::Spec spec{3100.,5600.,240.};
    Contact::Patches patches{};
    for(int i=0;i<4;++i)
        patches[i]={i<2?-1.:1.,i%2?1.1:-1.1,7602.75,{i<2?.82:.43,.5,.37,.64,.016}};
    TrackMeter meter;
    double peak=0.;
    for(int hz:{30,60,120,240})for(int dir:{1,-1}){
        Contact::Motion motion{},reference{};
        TrackMeter run;
        for(int k=0;k<5*hz;k++){
            const double dt=1./hz;
            const double before=Contact::kinetic(spec,motion);
            Contact::Control u{};
            if(k<3*hz)u.motor={dir*4200.,dir*3300.};
            if(k>=hz&&k<2*hz)u.sideBrake[1]=5400.;
            if(k>=3*hz)u.brake=4100.;
            const auto drive=u.motor;
            std::array<double,2> wind{-.8*dir,1.1*dir};
            for(int j=0;j<2;j++)u.motor[j]+=wind[j];
            Contact::Force external{dir*70.,-25.,15.};
            TrackWork work;
            auto res=Contact::advance(spec,patches,motion,u,external,dt,&work);
            auto none=Contact::advance(spec,patches,reference,u,external,dt);
            require(motion.forward==reference.forward&&motion.right==reference.right&&motion.yaw==reference.yaw&&
                    motion.belt==reference.belt&&res.travel==none.travel&&res.heat==none.heat,"observer changed trajectory");
            auto s=TrackEnergy::measure(work,drive,wind);
            peak=std::max(peak,std::abs(s.residual()));
            require(std::abs(s.residual())<1.e-8&&std::abs(s.delta-(Contact::kinetic(spec,motion)-before))<1.e-8,"step balance");
            require(std::abs(s.brake[0]+s.brake[1]-res.brakeLoss)<1.e-8&&s.slip>=0.&&s.slip<=res.heat,"loss channels");
            if(k>=hz&&k<2*hz)require(s.brake[0]==0.,"wrong brake");
            run.record(s,dt);
        }
        const auto& t=run.total();
        require(t.brake[1]>0.&&t.rolling>0.&&t.slip>0.&&t.motor[0]>0.&&t.motor[1]>0.,"drive exercise");
        require(run.ready()&&std::abs(t.residual())<1.e-6&&std::abs(t.delta-Contact::kinetic(spec,motion))<1.e-8,"total balance");
    }
    Contact::Motion airborne{};
    TrackWork air;
    for(auto& patch:patches)patch.normal=0.;
    Contact::advance(spec,patches,airborne,{{2400.,0.},0.},{},.01,&air);
    require(std::abs(air.driveDistance[0]-.0005)<1.e-12&&air.slipJ==0.,"free belt work");
    auto stopped=TrackEnergy::measure(air,{2400.,0.},{},1.2);
    require(std::abs(stopped.delta)<1.e-10&&std::abs(stopped.residual())<1.e-10,"stop loss");
    TrackEnergy flow;flow.motor[0]=flow.delta=12.;
    meter.record(flow,.12);require(!meter.ready(),"early period");
    meter.record(flow,.12);require(std::abs(meter.window().delta-20.)<1.e-10,"split window");
    meter.record({},.16);require(std::abs(meter.window().delta-4.)<1.e-10,"carry");
    meter.record({},.2);require(meter.window().delta==0.&&meter.total().delta==24.,"idle");
    rejects([&]{meter.record({},0.);});
    rejects([&]{meter.record({},.3);});
    rejects([&]{meter.record({},std::numeric_limits<double>::quiet_NaN());});
    rejects([&]{TrackEnergy::measure({}, {}, {}, -1.);});
    require(meter.total().delta==24.,"invalid reading mutated total");
    FreeTurbine::Profile p{350000.,.4,.75,.52,.78};
    FreeTurbine engine{true,p.idle};
    for(int k=0;k<900;k++){
        engine.advance(p,1./120.,1.);
        std::array<double,2> force{52000.,26000.};
        engine.transmit(p,force,{12.,7.});
        require(force[0]==force[1]*2.&&engine.shaftW<=p.ratedW+.0001&&engine.shaftW>=0.,"shaft power");
    }
    require(engine.shaftW>349000.,"spool");
    engine.enabled=false;engine.advance(p,.01,1.);
    std::array<double,2> force{12000.,8000.};engine.transmit(p,force,{0.,5.});
    require(force[0]==0.&&force[1]==0.&&engine.shaftW==0.,"off");
    auto bad=p;bad.idle=1.;rejects([&]{engine.advance(bad,.01,1.);});
    bad=p;bad.efficiency=0.;rejects([&]{engine.transmit(bad,force,{});});
    std::cout<<"PASS both directions, left/right braking, 30-240 Hz, turbine, window carry, max step residual "<<peak<<" J\n";
    return 0;
}catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}
