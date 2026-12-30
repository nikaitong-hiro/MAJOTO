#pragma once
#include "Core/Math.hpp"
#include <cmath>
#include <stdexcept>

namespace ge::physics {
// A non-owning, synchronous query. No dependency on a particular grid,
// weather model or dynamics system. SI units in the world frame.
struct LocalWind {
    using V=math::Vec3;
    struct Air { V velocity; double density,viscosity; };
    using Sample=Air(*)(const void*,V);
    const void* state{};
    Sample sample{};
    explicit operator bool()const{return sample!=nullptr;}
    Air at(V point)const{
        if(!sample)throw std::logic_error("empty local wind");
        const auto air=sample(state,point);
        if(!(air.density>0.&&air.density<=10.&&air.viscosity>0.&&air.viscosity<.1&&
             std::isfinite(math::dot(air.velocity,air.velocity))))
            throw std::invalid_argument("invalid local wind");
        return air;
    }
    // Effective spheres in a dilute suspension, gravity handled by the
    // caller. Use Cd*Re, finite in the Stokes limit, and freeze the rate
    // for one kick. No overshoot, including very small diameter parcels.
    static V entrain(V velocity,Air air,double diameter,double materialDensity,double dt){
        if(!(diameter>0.&&diameter<=1.&&materialDensity>0.&&std::isfinite(materialDensity)&&
             dt>=0.&&dt<=1.&&air.density>0.&&air.density<=10.&&air.viscosity>0.&&air.viscosity<.1))
            throw std::invalid_argument("invalid parcel");
        const auto delta=air.velocity-velocity;
        const double speed=std::sqrt(math::dot(delta,delta));
        if(!std::isfinite(speed))throw std::invalid_argument("invalid relative speed");
        if(speed==0.||dt==0.)return velocity;
        const double re=air.density*diameter*speed/air.viscosity;
        const double cdRe=re<1000.?24.*(1.+.15*std::pow(re,.687)):.44*re;
        const double rate=.75*air.viscosity*cdRe/(materialDensity*diameter*diameter);
        return velocity+delta*(-std::expm1(-dt*rate));
    }
};
}
