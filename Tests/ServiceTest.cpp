#include "Physics/Liquid.hpp"
#include "Physics/Modules.hpp"
#include <cmath>
#include <iostream>
#include <source_location>
using namespace ge::physics;
static void check(bool ok,std::source_location l=std::source_location::current()){
    if(!ok)throw std::runtime_error("service check line "+std::to_string(l.line()));
}
template<class F>void reject(F f){
    try{f();}catch(const std::invalid_argument&){return;}check(false);
}
int main(int argc,char** argv)try{
    using matter::Water;
    check(argc==2);
    const std::string test=argv[1];
    if(test=="material"){
        const auto& m=matter::lookup("water",1);
        check(m.latent==334000.&&m.cpLiquid==4186.);
        reject([]{matter::lookup("water",0);});reject([]{matter::lookup("unknown",1);});
        auto warm=Water::at(3000000,303.15);
        warm.admit(Water::at(1000000,283.15));
        check(warm.mg==4000000&&std::abs(warm.state().kelvin-298.15)<1.e-8);
        auto ice=Water::at(1000000,268.15);
        ice.heat(5.*2090.+167000.);
        check(ice.state().iceKg==.5&&ice.state().liquidKg==.5&&ice.state().kelvin==273.15);
        auto half=ice.withdraw(500000);
        ice.admit(half);ice.heat(167000.+4186.);
        check(ice.state().iceKg==0.&&ice.mg==1000000&&ice.state().kelvin==274.15);
        auto b=ice.enthalpyJ;
        reject([&]{ice.withdraw(-1);});reject([&]{ice.heat(1.e9);});
        check(ice.enthalpyJ==b&&ice.mg==1000000);
        std::cout<<"PASS closed melting, property domain, thermal mixing and atomic rejection\n";return 0;
    }
#if MAJOTO_HAS_REACTION
    if(test=="conversion"){
        auto a=matter::convert({5,0,150,0},4.);
        auto b=matter::convert(matter::convert({5,0,150,0},1.),3.);
        check(std::abs(a.sensibleJ-b.sensibleJ)<1.e-10&&a.convertedKg>0.);
        check(a.originalKg+a.convertedKg==5.&&a.chemicalJ+a.sensibleJ==150.);
        std::cout<<"PASS isolated fictional indicator\n";return 0;
    }
#endif
#if MAJOTO_HAS_LIQUID
    using namespace ge::physics::service;
    if(test=="airport"){
        for(int level:{0,1}){
            auto rig=Station::cabin();
            if(level){rig.command(Command::pause);rig.command(Command::precision);rig.command(Command::pause);}
            rig.command(Command::heater);check(!rig.meter().heating&&rig.sample().mg==0);
            rig.command(Command::run);rig.advance(3.);check(rig.delivered()==0&&rig.retained()>0);
            rig.advance(112.);auto held=rig.delivered();
            check(held>50000000&&held<60000000&&rig.retained()==2000000);
            rig.command(Command::sensor);rig.advance(4.);rig.command(Command::pause);
            rig.disconnect();rig=Station::load(rig.save());
            rig.command(Command::pause);rig.command(Command::sensor);rig.advance(100.,280.,295.15);
            check(rig.delivered()==held&&rig.meter().litresSec==0.&&!rig.meter().requested);
            rig.command(Command::run);rig.advance(450.);
            check(rig.complete()&&rig.source().mg==0&&rig.receiver().mg==200000000&&
                  rig.retained()==2000000&&rig.withdrawn()==202000000&&rig.meter().completions==1);
            rig=Station::load(rig.save());rig.command(Command::run);rig.advance(120.);
            check(rig.meter().completions==1&&rig.receiver().mg==200000000&&std::abs(rig.heatError())<.001);
            std::cout<<"PASS cabin 202=200+2 kg, pause, disconnect, resume, heat_J="<<rig.heatError()<<" fine="<<level<<"\n";
        }
        double temp[2]{};
        for(int fine=0;fine<=1;++fine){
            Station s;
            if(fine){s.command(Command::pause);s.command(Command::precision);s.command(Command::pause);}
            auto initial=s.receiver().cylinder(15.,.19,.75);
            s.command(Command::run);s.command(Command::heater);
            s.advance(.4);check(s.withdrawn()==0&&s.meter().ticks==48);
            s.advance(1.2);
            check(s.retained()==s.withdrawn()&&s.retained()>0&&s.delivered()==0);
            s.command(Command::power);
            auto held=s.withdrawn();const auto ice=s.sample().enthalpyJ;
            s.advance(3.);check(held==s.withdrawn()&&s.sample().enthalpyJ==ice);
            s=Station::load(s.save());s.command(Command::power);
            s.advance(6.);check(s.retained()==2000000&&s.delivered()>0);
            for(auto cmd:{Command::sensor,Command::valve,Command::run}){
                s.command(cmd);held=s.withdrawn();s.advance(1.);
                check(s.withdrawn()==held&&s.meter().litresSec==0.);
                s=Station::load(s.save());s.command(cmd);s.advance(.6);check(s.withdrawn()>held);
            }
            s.command(Command::pause);auto checkpoint=s.save();s.advance(1.);check(s.save()==checkpoint);
            reject([&]{Station::load(checkpoint+" 0");});reject([&]{Station::load(checkpoint.substr(0,35));});
            auto bad=checkpoint;bad.replace(bad.find("water 1"),7,"water 2");reject([&]{Station::load(bad);});
            s.command(Command::pause);s.advance(.001);
            auto clone=Station::load(s.save());
            s.advance(25.);
            for(int i=0;i<1500;++i)clone.advance(1./60.);
            check(s.save()==clone.save());
            check(s.complete()&&s.withdrawn()==10000000&&s.delivered()==8000000&&s.retained()==2000000);
            auto body=s.receiver().cylinder(15.,.19,.75);
            check(body.kg==initial.kg+8.&&body.axes.xx>initial.axes.xx&&body.axes.yy>initial.axes.yy);
            s.command(Command::run);s.advance(30.);
            check(s.meter().completions==1&&s.meter().outages==1&&s.meter().faults==1);
            check(s.sample().mg==250000&&std::abs(s.sample().state().kelvin-278.15)<1.e-8);
            check(std::abs(s.heatError())<1.e-4&&std::abs(s.electricalError())<1.e-6);
            temp[fine]=s.receiver().state().kelvin;
            std::cout.precision(14);
            std::cout<<"fine="<<fine<<" source_delta=-10 kg sink_delta=8 kg line_delta=2 kg error=0 mg K="
                <<temp[fine]<<" heat_J="<<s.heatError()<<" electrical_J="<<s.electricalError()<<" Ixx="<<body.axes.xx<<'\n';
        }
        check(std::abs(temp[0]-temp[1])<.01);
        std::cout<<"PASS 10 = 8 + 2, stop, outage, valve, sensor, resume, sealed melt, inertia\n";return 0;
    }
#endif
    return 1;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}
