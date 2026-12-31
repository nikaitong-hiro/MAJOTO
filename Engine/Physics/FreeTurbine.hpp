#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace ge::physics {
// Reduced, fixed-step ground powerplant. Spool is a normalised sound and
// response coordinate. The loss curve and time constants belong to the game.
struct FreeTurbine {
    struct Profile {
        double ratedW, idle, riseSeconds, fallSeconds, efficiency;
    };
    bool enabled=true;
    double spool{},load{},shaftW{};
    void validate(const Profile& p)const{
        if(!(p.ratedW>0.&&p.idle>=0.&&p.idle<1.&&p.riseSeconds>0.&&p.fallSeconds>0.&&
             p.efficiency>0.&&p.efficiency<=1.&&spool>=0.&&spool<=1.&&load>=0.&&load<=1.)||
           !std::isfinite(p.ratedW+p.riseSeconds+p.fallSeconds))
            throw std::invalid_argument("invalid turbine profile or state");
    }
    void advance(const Profile& p,double dt,double request){
        validate(p);
        if(!std::isfinite(dt)||dt<0.||!std::isfinite(request))
            throw std::invalid_argument("invalid turbine step");
        if(dt==0.)return;
        const double throttle=enabled?std::clamp(request,0.,1.):0.;
        const double target=enabled?p.idle+(1.-p.idle)*throttle:0.;
        const double tau=target>spool?p.riseSeconds:p.fallSeconds;
        spool+=(target-spool)*(-std::expm1(-dt/tau));
        load+=(throttle-load)*(-std::expm1(-dt/.19));
        if(!enabled&&spool<.001)spool=0.;
        shaftW=0.;
    }
    // Preserve the requested left/right force split while limiting positive belt
    // work. The low-speed regularisation bounds available torque at rest.
    void transmit(const Profile& p,std::array<double,2>& force,
                  const std::array<double,2>& belt){
        validate(p);
        for(int i=0;i<2;++i)if(!std::isfinite(force[i])||!std::isfinite(belt[i]))
            throw std::invalid_argument("invalid turbine load");
        const double power=std::clamp((spool-p.idle)/(1.-p.idle),0.,1.);
        const double allowance=enabled?p.ratedW*p.efficiency*power*load:0.;
        double demand=0.;
        for(int i=0;i<2;++i)demand+=std::max(0.,force[i]*belt[i]);
        const double staticCost=(std::abs(force[0])+std::abs(force[1]))*2.25;
        if(!std::isfinite(demand)||!std::isfinite(staticCost))
            throw std::invalid_argument("turbine demand overflow");
        const double scale=std::min(1.,allowance/std::max({1.,staticCost,demand}));
        for(double& f:force)f*=scale;
        shaftW=demand*scale/p.efficiency;
    }
};
}
