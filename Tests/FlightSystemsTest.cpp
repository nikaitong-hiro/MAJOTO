#include "Physics/FlightSystems.hpp"
#include "Physics/FlightSound.hpp"
#include "Physics/Thermal.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ge::physics;
using namespace ge::physics::avionics;
namespace {
void require(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
template<class F> void invalid(F fn){
    try{fn();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("bad input accepted");
}
void circuit(){
    const auto supply=solve(std::array{Generator{30.,1.,50.},Generator{5.,1.,5.}},.5);
    require(std::abs(supply.voltage-20.)<1.e-11&&supply.amps[1]==0.,"droop or reverse leakage");
    require(std::abs(supply.loadW+supply.lineLossW-300.)<1.e-9,"power budget");
    require(std::abs(solve(std::array{Generator{28.,1.,3.}},1.).voltage-3.)<1.e-11,"current limit");
    invalid([]{solve(std::array{Generator{28.,0.,3.}},.1);});
    thermal::Body coarse{280.,100.},fine=coarse;
    thermal::Flux flux{supply.lineLossW,280.,5.};
    double energy=0.;
    for(int i=0;i<120;++i){
        const auto t=thermal::advance(coarse,flux,1./120.);
        energy+=t.storedJ+t.rejectedJ;
        for(int j=0;j<4;++j)thermal::advance(fine,flux,1./480.);
    }
    require(std::abs(coarse.kelvin-fine.kelvin)<1.e-10&&
        std::abs(fine.kelvin-(300.-20.*std::exp(-.05)))<1.e-10&&
        std::abs(energy-100.)<1.e-9,"thermal balance");
    const auto before=coarse.kelvin;
    invalid([&]{thermal::advance(coarse,{1.,300.,-1.},1.);});
    require(coarse.kelvin==before,"partial thermal update");
    thermal::advance(coarse,{100.,0.,0.},1.);
    require(coarse.kelvin==before+1.,"isolated thermal mass");
    std::cout<<"PASS DC power, protection, heat conservation, 120 vs 480 Hz\n";
}
void radar(){
    Supply on{};on.voltage=28.;
    const ge::math::Vec3 position{0.,1000.,0.};
    const std::array cloud{Cloud{0.,-10500.,500.,1500.,1400.,1400.,.8}};
    auto view=scan(on,true,position,0.,0.,36.,cloud);
    require(view.powered&&view.echo[32][10]>.7f&&view.peakDelayUs>60.&&view.peakDelayUs<80.,"range or heading");
    require(std::abs(round_trip(149896229.)-1.)<1.e-12,"echo delay");
    require(scan(on,true,position,180.,0.,36.,cloud).peak==0.&&
            scan(on,true,position,0.,0.,36.,cloud,15.).peak==0.,"rear or high beam");
    const std::array shadow{cloud[0],Cloud{0.,-4500.,500.,1500.,2000.,3000.,3.}};
    require(scan(on,true,position,0.,0.,36.,shadow).echo[32][10]<view.echo[32][10],"attenuation");
    require(!scan(on,false,position,0.,0.,36.,cloud).powered,"switched off");
    on.voltage=21.;require(!scan(on,true,position,0.,0.,36.,cloud).powered,"undervoltage");
    invalid([&]{scan(on,true,position,0.,0.,0.,cloud);});
    FixedWing f;f.reset(1,{-6200.,1200.,-1800.},0.,155.);
    auto low=weather(f,true,0.,37.04,0,-3),high=weather(f,true,0.,37.04,0,3);
    require(low.echo[32][4]<high.echo[32][4]&&low.eta>0.&&low.eta<35.&&low.eta==high.eta,"gain or ETA");
    require(weather(f,true,0.,37.04,15,-2).eta==low.eta,"forecast independence");
    auto silent=weather(f,true,0.,37.04,0,0,true,false);
    require(silent.powered&&silent.peak==0.&&silent.eta<0.&&silent.carrier.drive==0.,"RF disconnect");
#if MAJOTO_HAS_AC
    auto dark=weather(f,true,0.,37.04,0,0,false,true);
    require(!dark.powered&&dark.supply.voltage>22.&&dark.peak==0.,"AC isolation");
    require(low.alternating.hz==400.&&low.alternating.realW>silent.alternating.realW&&low.carrier.drive>0.,"aircraft feed");
#endif
    require(low.echo==weather(f,true,0.,37.04,0,-3).echo,"repeatability");
    std::cout<<"PASS heading, tilt, gain, two-way rain attenuation and independent warning\n";
}
void engines(){
    for(int type=0;type<5;++type){
        FixedWing f;f.reset(type,{0.,1200.,0.},0.,160.);
        require(bus(f,true).loadW>bus(f,false).loadW,"load");
        ge::audio::MotorMixer mixer;
        auto sound=ge::audio::listen(f,false);
        require(sound.count==f.engine_count(),"voice count");
        std::array<short,24576> pcm{};
        mixer.render(sound,pcm);
        require(std::any_of(pcm.begin(),pcm.end(),[](short x){return std::abs(int(x))>100;}),"silent engine");
        for(int n=1;n<=f.engine_count();++n){
            f.set_engine_out(n,true);
            require(bus(f,true).online==f.engine_count()-n&&!ge::audio::listen(f,false).engine[n-1].running,"isolation");
        }
        require(!weather(f,true,0.,37.04).powered,"power loss");
        f.set_engine_out(1,false);
        require(weather(f,true,0.,37.04).powered,"restart");
        sound.muted=true;mixer.render(sound,pcm);
        require(pcm.back()==0,"mute");
        invalid([&]{mixer.render(sound,std::span(pcm).first(3));});
    }
    std::cout<<"PASS five aircraft, generator isolation, power return and mute\n";
}
}
int main()try{circuit();radar();engines();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
