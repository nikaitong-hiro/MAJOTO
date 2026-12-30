#pragma once
#include "Core/Math.hpp"
#include <cmath>
#include <stdexcept>

namespace ge::physics::mechanics {
using math::Vec3;
// Principal inertia, kg m^2. Rotation remains in body axes. Midpoint integration
// includes the gyroscopic term even when external moment is zero.
struct Inertia {
    double xx,yy,zz;
    Vec3 momentum(Vec3 w) const {return {xx*w.x,yy*w.y,zz*w.z};}
    Vec3 derivative(Vec3 w,Vec3 moment) const {
        const Vec3 total=moment-cross(w,momentum(w));
        return {total.x/xx,total.y/yy,total.z/zz};
    }
    Vec3 advance(Vec3 w,Vec3 moment,double dt) const {
        return w+derivative(w+derivative(w,moment)*(.5*dt),moment)*dt;
    }
};

// All vectors use SI. Separate world force and body moments explicitly so
// forces can be accumulated without rotating the resultant back into world space.
struct Loads {
    Vec3 worldN{},bodyNm{};
    static Vec3 moment(Vec3 offsetBodyM,Vec3 forceBodyN){
        return cross(offsetBodyM,forceBodyN);
    }
    void add(Vec3 worldForce,Vec3 bodyCouple={}){
        worldN=worldN+worldForce;
        bodyNm=bodyNm+bodyCouple;
    }
    template<class Frame>
    void at(const Frame& frame,Vec3 forceBodyN,Vec3 offsetFromCG){
        add(frame.world(forceBodyN),moment(offsetFromCG,forceBodyN));
    }
};

struct Motion {
    Vec3 velocityWorld,omegaBody;
};
struct BodyMass {
    double kg;
    Inertia axes;
    [[nodiscard]] Motion step(Motion previous,Loads applied,Vec3 gravityWorld,double dt)const{
        const auto finite=[](Vec3 v){
            return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);
        };
        if(!(kg>0.&&axes.xx>0.&&axes.yy>0.&&axes.zz>0.&&dt>=0.)||
           !std::isfinite(kg)||!finite({axes.xx,axes.yy,axes.zz})||!std::isfinite(dt)||
           !finite(applied.worldN)||!finite(applied.bodyNm)||!finite(gravityWorld)||
           !finite(previous.velocityWorld)||!finite(previous.omegaBody))
            throw std::invalid_argument("invalid SI mass, state, step or applied loads");
        if(dt==0.)return previous;
        const Motion next{previous.velocityWorld+(applied.worldN*(1./kg)+gravityWorld)*dt,
                          axes.advance(previous.omegaBody,applied.bodyNm,dt)};
        if(!finite(next.velocityWorld)||!finite(next.omegaBody))
            throw std::overflow_error("nonfinite rigid motion");
        return next;
    }
};
}
