#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>

namespace ge::physics::aircraft {
using math::Vec3;

// SI, radians. Aircraft components use forward/right/down in that order.
// Here world X/Y/-Z are east/up/north. Positive yaw turns north toward east.
struct Frame {
    Vec3 nose,right,down;
    double sb,cb,st,ct;

    static Frame at(Vec3 angles){
        const double sb=std::sin(angles.x),cb=std::cos(angles.x);
        const double st=std::sin(angles.y),ct=std::cos(angles.y);
        const double sh=std::sin(angles.z),ch=std::cos(angles.z);
        const Vec3 east{ch,0.,sh},nadir{sh*st,-ct,-ch*st};
        return {{sh*ct,st,-ch*ct},east*cb+nadir*sb,nadir*cb-east*sb,sb,cb,st,ct};
    }
    Vec3 local(Vec3 world) const {
        return {dot(world,nose),dot(world,right),dot(world,down)};
    }
    Vec3 world(Vec3 local) const {
        return nose*local.x+right*local.y+down*local.z;
    }
    // 3-2-1 kinematics for the assisted attitude envelope, away from +/-90 pitch.
    Vec3 body_rates(Vec3 euler) const {
        return {euler.x-st*euler.z,cb*euler.y+sb*ct*euler.z,-sb*euler.y+cb*ct*euler.z};
    }
    Vec3 angle_rates(Vec3 body) const {
        const double yaw=(sb*body.y+cb*body.z)/ct;
        return {body.x+st*yaw,cb*body.y-sb*body.z,yaw};
    }
};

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

// Wind basis in world space. Constructed algebraically to stay orthonormal
// even at zero speed or pure lateral flow.
struct Flow {
    Vec3 along,lift,side;
    double alpha,beta;
    static Flow at(const Frame& body,Vec3 airVelocity){
        const auto local=body.local(airVelocity);
        const double xz=std::hypot(local.x,local.z);
        const double alpha=xz>1.e-9?std::atan2(local.z,local.x):0.;
        const double beta=std::atan2(local.y,xz);
        const Vec3 up=body.nose*std::sin(alpha)-body.down*std::cos(alpha);
        const Vec3 axial=cross(up,body.right);
        const Vec3 motion=axial*std::cos(beta)+body.right*std::sin(beta);
        return {motion,up,cross(motion,up),alpha,beta};
    }
    Vec3 force(double normal,double drag,double lateral) const {
        return lift*normal-along*drag+side*lateral;
    }
};
}
