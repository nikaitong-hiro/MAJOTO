#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string_view>

namespace ge::physics {
// Longitudinal stations in metres from the reference CG, positive forward.
// Synthetic loading envelopes for game aircraft. Each zone includes
// both sides of the aisle. Lateral wing fuel is always split equally.
struct LoadSheet {
    int front{},rear{};
    double frontHold{},rearHold{},centre{},wings{};
    // Optional potable-water payload. Milligrams match the service ledger,
    // independent of hold capacity, passenger seats and engine fuel.
    std::int64_t potableMg{};
    [[nodiscard]] double waterKg() const{return double(potableMg)*1.e-6;}
    [[nodiscard]] double fuel() const{return centre+wings;}
    bool operator==(const LoadSheet&) const=default;
};
struct Airframe {
    double empty,seatArm,holdArm,wingArm,maxMass;
    int seatsPerZone;
    double holdLimit;
    LoadSheet standard;
    double roll,pitch,yaw; // reference inertias with standard payload and full dispatch fuel
};
inline constexpr Airframe airframes[]{
    {42000.,5.8,8.,5.8,78000.,90,4000.,{60,60,1600.,1600.,4000.,6000.},2.18e6,4.45e6,5.94e6},
    {32200.,5.2,7.,4.9,65000.,72,3000.,{50,50,1500.,1500.,4000.,6000.},1.68e6,3.82e6,4.96e6},
    // Crew is included in the fixed mass for the three military models.
    {15100.,0.,0.,3.1,24600.,0,0.,{0,0,0.,0.,2000.,3000.},8.9e4,3.80e5,4.30e5},
    {22400.,0.,0.,2.8,36200.,0,0.,{0,0,0.,0.,3000.,4500.},1.43e5,7.7e5,8.75e5},
    {95600.,0.,0.,9.7,161000.,0,0.,{0,0,0.,0.,16000.,24000.},12.1e6,23.0e6,31.0e6}
};
inline constexpr int aircraftCount=int(std::size(airframes));
inline constexpr std::array<std::string_view,aircraftCount> aircraftNames{"a320","trident","su27","mig25","tu95"};
inline constexpr bool interceptor(int t){return t==2 || t==3;}
inline constexpr int station_count(int t){return t==1?3:t==4?4:2;}
inline constexpr double centre_limit(int t){return t==2?3600.:t==3?5400.:t==4?26000.:6000.;}
inline constexpr double wing_limit(int t){return t==2?5400.:t==3?8100.:t==4?39000.:12000.;}
inline const Airframe& airframe(int type){
    if(type<0 || type>=aircraftCount)throw std::invalid_argument("Invalid airframe");
    return airframes[type];
}
inline constexpr std::array<std::string_view,7> loadNames{
    "standard","light","full","forward","aft","transfer","reserve"
};
inline LoadSheet load_preset(int type,std::string_view name){
    auto a=airframe(type).standard;
    if(name=="standard")return a;
    if(type>=2){
        if(name=="light"){a.centre*=.5;a.wings*=.5;}
        else if(name=="full"){a.centre=centre_limit(type)*.95;a.wings=wing_limit(type)*.95;}
        else if(name=="forward" || name=="aft"){
            const double shift=(name=="forward"?1.:-1.)*a.centre*.5;
            a.centre+=shift;a.wings-=shift;
        }else if(name=="transfer")a.centre=2.;
        else if(name=="reserve"){a.centre=0.;a.wings=2.;}
        else throw std::invalid_argument("Unknown load preset");
        return a;
    }
    if(name=="light")return {15,15,400.,400.,0.,4500.};
    if(name=="full")return {airframe(type).seatsPerZone,airframe(type).seatsPerZone,
        type?2300.:2700.,type?2300.:2700.,5400.,8100.};
    if(name=="forward" || name=="aft"){
        const int shift=name=="forward"?15:-15;
        a.front+=shift;a.rear-=shift;
        a.frontHold+=shift*40.;a.rearHold-=shift*40.;
        return a;
    }
    if(name=="transfer")a.centre=2.;
    else if(name=="reserve"){a.centre=0.;a.wings=2.;}
    else throw std::invalid_argument("Unknown load preset");
    return a;
}
struct MassProperties {
    double kg,cg,ixx,iyy,izz,centre,wings;
    [[nodiscard]] double fuel() const{return centre+wings;}
};

// A320neo standard usable volume 200 L. Longitudinal location and shape
// are game estimates, independent of the external fill-panel location.
inline constexpr std::int64_t potableLimitMg=200000000;
inline constexpr double potableArm=-8.;
namespace detail {
// Subtract the standard stations from the calibrated reference moments, then
// add current stations. Translate the resulting tensor to the moving CG.
inline MassProperties distribution(const Airframe& a,const LoadSheet& s,double used){
    const double centre=std::max(0.,s.centre-used);
    const double wings=std::max(0.,s.wings-std::max(0.,used-s.centre));
    const auto& ref=a.standard;
    const double people=90.*(s.front+s.rear),holds=s.frontHold+s.rearHold;
    const double water=s.waterKg();
    const double mass=a.empty+people+holds+centre+wings+water;
    const double cg=(90.*(s.front-s.rear)*a.seatArm+(s.frontHold-s.rearHold)*a.holdArm+
                     .6*centre-.4*wings+water*potableArm)/mass;
    const double dx2=(people-90.*(ref.front+ref.rear))*a.seatArm*a.seatArm+
        (holds-ref.frontHold-ref.rearHold)*a.holdArm*a.holdArm+
        .36*(centre-ref.centre)+.16*(wings-ref.wings)+water*potableArm*potableArm-mass*cg*cg;
    const double dy2=(wings-ref.wings)*a.wingArm*a.wingArm;
    // Uniform liquid in a centred upright tank. Body axes X forward,
    // Y right, Z down. Pitch/yaw receive the parallel-axis term above.
    constexpr double r2=.32*.32;
    const double height=water/(1000.*3.141592653589793*r2);
    const double transverse=water*(3.*r2+height*height)/12.;
    return {mass,cg,a.roll+dy2+transverse,a.pitch+dx2+transverse,
            a.yaw+dx2+dy2+water*r2*.5,centre,wings};
}
}
inline bool valid_load(int type,const LoadSheet& s){
    const auto& a=airframe(type);
    if(s.potableMg<0||s.potableMg>(type==0?potableLimitMg:0))return false;
    if(!(s.front>=0 && s.front<=a.seatsPerZone && s.rear>=0 && s.rear<=a.seatsPerZone &&
         s.frontHold>=0. && s.frontHold<=a.holdLimit && s.rearHold>=0. && s.rearHold<=a.holdLimit &&
         s.centre>=0. && s.centre<=centre_limit(type) && s.wings>=0. && s.wings<=wing_limit(type)))return false;
    if(detail::distribution(a,s,0.).kg>a.maxMass)return false;
    // CG is monotone within each draw phase. Check both tanks' endpoints,
    // including zero fuel, to reject sheets which would drift out of limits.
    for(double used:{0.,s.centre,s.fuel()})
        if(std::abs(detail::distribution(a,s,used).cg)>.60)return false;
    return true;
}
}
