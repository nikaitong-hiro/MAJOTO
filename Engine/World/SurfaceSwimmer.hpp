#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::world {
// A surface controller for upright characters. The calling world constrains
// the displacement against its own banks, obstacles and moving supports.
// Use SI units, Y up and substeps no longer than 1/60 second.
struct SwimProfile {
    double entryDepth, floatDepth, kickDepth;
    double pace, sprint, acceleration;
    double gravity, kickSpeed, response, damping, sinkLimit, riseLimit;
};
class SurfaceSwimmer {
    SwimProfile profile_;
    math::Vec3 velocity_{};
    static bool finite(math::Vec3 v){
        return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
    }
public:
    explicit SurfaceSwimmer(SwimProfile p):profile_(p){
        for(double v:{p.entryDepth,p.floatDepth,p.kickDepth,p.pace,p.sprint,p.acceleration,
                      p.gravity,p.kickSpeed,p.response,p.damping,p.sinkLimit,p.riseLimit})
            if(!(v>0.)||!std::isfinite(v))throw std::invalid_argument("Invalid swimming parameter");
        if(p.pace>p.sprint||p.entryDepth>=p.floatDepth||p.entryDepth>p.kickDepth)
            throw std::invalid_argument("Inconsistent swim thresholds");
    }
    math::Vec3 velocity()const noexcept{return velocity_;}
    bool immersed(double depth)const noexcept{return depth>profile_.entryDepth;}
    void reset(math::Vec3 velocity={}){
        if(!finite(velocity))throw std::invalid_argument("Invalid swim velocity");
        velocity_=velocity;
    }
    // Depth is measured from the feet, not the camera. A kick is a press,
    // never a held key. Resting against the bed suppresses the impulse.
    math::Vec3 step(double dt,double depth,bool supported,math::Vec3 wish,bool fast,bool kick){
        if(!std::isfinite(dt)||dt<0.||dt>1./60.+1.e-10||!std::isfinite(depth)||!finite(wish))
            throw std::invalid_argument("Invalid swimming step");
        if(dt==0.)return {};
        const auto& p=profile_;
        const double speed=(fast?p.sprint:p.pace)/std::max(1.,std::hypot(wish.x,wish.z));
        const double dx=wish.x*speed-velocity_.x,dz=wish.z*speed-velocity_.z;
        const double change=std::hypot(dx,dz);
        const double factor=change>0.?std::min(1.,p.acceleration*dt/change):0.;
        velocity_.x+=dx*factor;velocity_.z+=dz*factor;
        if(supported&&velocity_.y<0.)velocity_.y=0.;
        if(immersed(depth)){
            // Integrate dv/dt = damping*(target-v) - g for one substep.
            double target=std::clamp((depth-p.floatDepth)*p.response,-p.sinkLimit,p.riseLimit);
            velocity_.y=std::lerp(velocity_.y,target-p.gravity/p.damping,-std::expm1(-p.damping*dt));
            if(kick&&depth>p.kickDepth&&!supported)velocity_.y=p.kickSpeed;
        }else velocity_.y-=p.gravity*dt;
        if(supported)velocity_.y=std::max(velocity_.y,0.);
        return velocity_*dt;
    }
};
}
