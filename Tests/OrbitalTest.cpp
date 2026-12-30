#include "Physics/Orbital.hpp"
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>
using namespace ge::physics::orbital;
using namespace ge::math;
void check(bool ok,std::source_location l=std::source_location::current()){
    if(!ok)throw std::runtime_error("Orbital test "+std::to_string(l.line()));
}
int main()try{
    const auto start=Rack::orbit(0.);
    const double period=start.period;
    check(period>5550.&&period<5560.&&!start.shadow);
    const auto middle=Rack::orbit(period/2.);
    const auto last=Rack::orbit(period);
    check(middle.shadow&&length(last.position-start.position)<.001&&std::abs(last.longitude)>20.);
    check(!Rack::orbit(start.untilEdge-.001).shadow&&Rack::orbit(start.untilEdge+.001).shadow);
    for(int i=0;i<97;++i){
        auto at=Rack::orbit(period*i/97.);
        check(std::abs(length(at.position)-Rack::radius)<1.e-6&&std::abs(dot(at.position,at.velocity))<1.e-4);
        const auto p=at.position;
        check(at.shadow==(p.x<0.&&std::hypot(p.y,p.z)<ge::world::space::earth_semimajor_m));
    }
    std::cout<<"orbit period="<<period<<" shadow begins="<<start.untilEdge<<" eclipse="<<2*middle.untilEdge<<" s\n";
    Rack a,b;a.command(Key::Pump);b.command(Key::Pump);
    a.advance(60.);
    for(int i=0;i<8640;++i)b.advance(1./144.);
    check(a.save()==b.save()&&a.totals().movedMg==288000&&a.offset()<0.);
    a.command(Key::Pause);auto old=a.save();a.advance(300.);check(a.save()==old);
    a.command(Key::Precision);a.command(Key::Pause);
    a.advance(.138);b=Rack::load(a.save());a.advance(600.);b.advance(600.);
    check(a.save()==b.save()&&a.offset()>0.);
    a.command(Key::Reverse);a.advance(2000.);
    check(a.tanks()[0].water.mg==7000000&&!a.pump());
    bool rejected=false;
    auto bad=old;bad.replace(bad.find("5712000"),7,"5712001");
    try{Rack::load(bad);}catch(...){rejected=true;}check(rejected);
    Rack coarse,fine;
    fine.command(Key::Pause);fine.command(Key::Precision);fine.command(Key::Pause);
    for(auto* p:{&coarse,&fine}){
        p->command(Key::Heat);p->advance(3800.);
        auto status=p->current();
        std::cout<<"cold fine="<<p->precision()<<" A="<<p->tanks()[0].water.state().kelvin
                 <<" B="<<p->tanks()[1].water.state().kelvin<<" ice kg="<<p->tanks()[1].water.state().iceKg<<"\n";
        check(status.locked&&!status.arrayW);
        p->command(Key::Pump);p->advance(25.);check(!p->totals().movedMg);
        p->command(Key::Heat);p->advance(2375.);
        check(p->totals().movedMg>0&&!p->current().locked);
        check(std::abs(p->powerError())<1.e-4&&std::abs(p->heatError())<1.e-4);
        p->save();
    }
    auto delta=std::abs(coarse.tanks()[1].water.state().kelvin-fine.tanks()[1].water.state().kelvin);
    check(delta<.04&&std::abs(coarse.totals().movedMg-fine.totals().movedMg)<15000);
    Rack off;off.command(Key::Battery);off.command(Key::Array);off.command(Key::Pump);
    off.advance(100.);check(off.current().brownout&&!off.totals().movedMg);
    off.command(Key::Battery);off.advance(10.);check(off.totals().movedMg>0);
    off.advance(86400.);off.save();
    check(off.charge()==0.&&off.totals().unservedJ>0.);
    Rack day;day.advance(86400.);day.save();
    std::cout<<"PASS 24 h charge Wh="<<day.charge()/3600.<<" dT="<<delta<<" K mass mg="
        <<day.tanks()[0].water.mg+day.tanks()[1].water.mg<<" power error J="<<day.powerError()
        <<" thermal error J="<<day.heatError()<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
