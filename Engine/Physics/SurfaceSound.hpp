#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <stdexcept>

namespace ge::audio {
// Coordinates and the right vector come from the final world-space camera.
// World audio never uses a mesh or cell pointer. Geometry may retire while
// the device drains a previous block.
struct SurfaceListening {
    math::Vec3 ear{},right{1,0,0},water{},motor{};
    double walkSpeed{},stride{},railSpeed{},railMetres{},braking{};
    double timber{}; // 0 = stone or pavement, 1 = wooden decking
    bool cabin{},passenger{},muted=true;
    double rapids{},fractureAge=-1.,rain{};
    math::Vec3 pumpAt{};
    double pump{},jet{};
    // Stable slots preserve the filter state of each small emitter.
    struct Outlet {
        math::Vec3 at{};
        double flow{},impact{},spray{}; // normalized
        bool open{};
    };
    std::array<Outlet,8> outlets{};
    bool pickupOnly{}; // isolated equipment vibration monitor
};

class SurfaceMixer {
    std::uint32_t rng=279419;
    double swell{},chop{},wheel{},tone{},wind{},foam{},low{},high{},clack{},heel{},body{};
    double waterGain{},motorGain{},balance{},bearing{},running{},brake{},master{},enclosed{},deck{};
    double lastStep{},lastRail{},surge{},impact{},boom{},rush{},shower{},drip{};
    double impeller{},pumpLevel{},jetLevel{},pumpPan{};
    struct OutletVoice {
        double level{},splash{},pan{},low{},mid{},resonance{},click{},tick{};
        bool open{};
    };
    std::array<OutletVoice,8> voices{};
    std::uint32_t waterSeed=97687;
    bool awake{};
    double noise(){
        rng=rng*1664525u+1013904223u;
        return double(rng>>8)/8388608.-1.;
    }
    static double advance(double& phase,double f){
        phase+=f/rate;
        phase-=std::floor(phase);
        return std::sin(2.*std::numbers::pi*phase);
    }
public:
    static constexpr int rate=48000;
    struct Source {double gain,pan;};
    static Source project(const SurfaceListening& l,math::Vec3 point,double reach){
        auto q=point-l.ear;
        const double d=math::length(q);
        if(!std::isfinite(d)||!(reach>0.))throw std::invalid_argument("invalid emitter");
        return {1./(1.+d*d/(reach*reach)),std::clamp(math::dot(q,l.right)/std::max(1.,d),-1.,1.)};
    }
    void render(const SurfaceListening& s,std::span<std::int16_t> stereo){
        if(stereo.size()%2||!std::isfinite(s.stride)||!std::isfinite(s.railMetres)||
           !(std::abs(s.railSpeed)<=100.)||!(s.walkSpeed>=0.&&s.walkSpeed<100.)||
           !(s.pump>=0.&&s.pump<=1.)||!(s.jet>=0.&&s.jet<=1.)||
           !(s.rain>=0.&&s.rain<=1.)||!(s.timber>=0.&&s.timber<=1.)||!(s.rapids>=0.&&s.rapids<=1.)||!std::isfinite(s.fractureAge)||!(s.braking>=0.&&s.braking<=1.)||
           !(std::abs(math::length(s.right)-1.)<.002))throw std::invalid_argument("invalid surface sound scene");
        if(stereo.empty())return;
        std::array<Source,8> outlet{};
        std::array<unsigned,8> audible{};
        int count=0;
        for(unsigned index=0;index<voices.size();++index){
            auto& v=voices[index];const auto& e=s.outlets[index];
            if(!(e.flow>=0.&&e.flow<=1.&&e.impact>=0.&&e.impact<=1.&&e.spray>=0.&&e.spray<=1.))
                throw std::invalid_argument("invalid outlet level");
            if(v.open!=e.open){
                if(awake&&!s.muted)v.click=1.;
                v.open=e.open;
            }
            if(!e.flow&&!e.impact&&v.level+v.splash+v.click<1.e-5)continue;
            outlet[index]=project(s,e.at,1.75);
            audible[count++]=index;
        }
        const auto station=project(s,s.pumpAt,4.);
        const auto sea=project(s,s.water,50.);
        const auto rail=s.passenger?Source{1.,0.}:project(s,s.motor,22.);
        const double speed=std::min(std::abs(s.railSpeed)/49.,1.);
        // Trigger transients on simulation distance. Holding a frame cannot
        // generate extra steps or repeated rail joints.
        if(awake&&!s.muted){
            if(!s.passenger&&s.walkSpeed>.12&&std::floor(s.stride*2.)!=std::floor(lastStep*2.))
                heel=std::min(1.,.24+s.walkSpeed*.15);
            if(speed>.015&&std::abs(s.railMetres-lastRail)<12.&&
               std::floor(s.railMetres/12.)!=std::floor(lastRail/12.))clack=std::sqrt(speed);
        }
        lastStep=s.stride;lastRail=s.railMetres;awake=!s.muted;
        if(s.muted&&master==0.){std::fill(stereo.begin(),stereo.end(),std::int16_t{});return;}
        for(size_t i=0;i<stereo.size();i+=2){
            master+=std::clamp((s.muted?0.:1.)-master,-1./1920.,1./1920.);
            waterGain+=(sea.gain-waterGain)*.0006;
            motorGain+=(rail.gain-motorGain)*.0008;
            balance+=(sea.pan-balance)*.0007;
            bearing+=(rail.pan-bearing)*.0007;
            running+=(speed-running)*.00042;
            brake+=(s.braking-brake)*.001;
            deck+=(s.timber-deck)*.001;
            enclosed+=((s.cabin?1.:0.)-enclosed)*.00062;
            const double n=noise(),m=noise();
            wind+=(n-wind)*.018;foam+=(n-foam)*.155;
            low+=(m-low)*.024;high+=(m-high)*.34;
            const double tide=.76+.17*advance(swell,.161)+.07*advance(chop,.38);
            surge+=(s.rapids-surge)*.00076;
            const auto age=s.fractureAge+double(i/2)/rate;
            const double hit=s.fractureAge<0.?0.:std::exp(-age*6.4);
            impact+=(hit-impact)*.034;
            boom+=(low-boom)*.009;
            rush+=(foam-rush)*.037;
            const double river=(surge*(10500.*wind+5600.*foam+5100.*rush)+
                impact*(48000.*boom+15600.*low+5300.*high));
            const double surf=((wind*3700.+foam*850.)*tide+river)*waterGain*(1.-.83*enclosed);
            const double rev=advance(wheel,28.+running*47.);
            const double buzz=advance(tone,56.+running*165.);
            const double rolling=420.*rev+120.*buzz+2350.*low+420.*high;
            const double engine=motorGain*((.19+.81*running)*rolling+
                clack*(3100.*high+2600.*rev)+brake*running*(920.*buzz+920.*high));
            const double step=heel*(5400.*low+1450.*high+deck*(3100.*buzz-700.*high));
            heel*=.99927;clack*=.99892;
            const double bed=wind*820.+(1.-.67*enclosed)*step;
            body+=(engine-body)*.023;
            const double rails=std::lerp(engine,body*.70,enclosed);
            shower+=(s.rain-shower)*.00055;
            // Aggregate rain hiss with intermittent higher-energy impacts.
            drip=std::max(.986*drip,n>.995?m*m:0.);
            pumpLevel+=(s.pump*station.gain-pumpLevel)*.00068;
            jetLevel+=(s.jet*station.gain-jetLevel)*.00054;
            pumpPan+=(station.pan-pumpPan)*.00055;
            double pumpSound{};
            if(pumpLevel>1.e-6||jetLevel>1.e-6){
                const double rotor=advance(impeller,38.+11.*s.pump);
                const auto vane=std::sin(2.*std::numbers::pi*4.*impeller);
                pumpSound=pumpLevel*(1020.*rotor+660.*vane+1400.*low)
                         +jetLevel*(2700.*(foam-wind)+1180.*high)*(.9+.1*rotor);
            }
            // Use an independent noise stream so a faucet cannot change
            // the waveform of footsteps or the train in a deterministic replay.
            double jetMid=0.,jetSide=0.;
            for(int j=0;j<count;++j){
                auto k=audible[j];auto& v=voices[k];
                const auto& e=s.outlets[k];const auto& source=outlet[k];
                v.level+=(e.flow*source.gain-v.level)*.003;
                v.splash+=(e.impact*source.gain-v.splash)*.002;
                v.pan+=(source.pan-v.pan)*.001;
                waterSeed=1664525u*waterSeed+1013904223u;
                const double white=double(waterSeed>>8)/8388608.-1.;
                v.low+=(white-v.low)*.044;
                v.mid+=(white-v.mid)*(.27+.42*e.spray);
                v.resonance=std::max(v.resonance*.992,white>.997?1.:0.);
                const double click=advance(v.tick,1110.+625.*v.click)*v.click;
                v.click*=.996;
                const double signal=source.gain*click*3400.+v.level*(3100.*(v.mid-v.low)+880.*white*e.spray)
                    +v.splash*(5700.*v.low+1800.*v.mid*v.resonance);
                jetMid+=signal;jetSide+=signal*v.pan*.74;
            }
            auto side=[&](double sign){
                const auto drops=(1850.+drip*5400.)*((sign>0?n:m)*.6+high*.4)*shower*(1.-.75*enclosed);
                auto raw=bed+drops+jetMid+sign*jetSide+pumpSound*(1.+sign*.66*pumpPan)+surf*(1.+sign*.66*balance)+rails*(1.+sign*.70*bearing);
                if(s.pickupOnly)raw=pumpSound*(1.+sign*.66*pumpPan);
                return std::int16_t(std::clamp(raw*master,-30000.,30000.));
            };
            stereo[i]=side(-1.);stereo[i+1]=side(1.);
        }
        if(!master)heel=clack=0.;
    }
};
}
