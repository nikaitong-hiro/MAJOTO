#include "Animation/ArmReach.hpp"
#include <algorithm>
#include <cmath>

namespace ge::animation {
using namespace math;
std::optional<ArmReach> reach_arm(Vec3 shoulder,Vec3 previousElbow,Vec3 target,
                                  Vec3 pole,double a,double b){
    const auto reach=target-shoulder,previous=previousElbow-shoulder;
    const double span=a+b,requested=length(reach);
    if(!(a>1.e-7&&b>1.e-7)||!std::isfinite(span*span)||!std::isfinite(requested)
       ||!std::isfinite(dot(previous,previous))||!std::isfinite(dot(pole,pole)))return {};
    const auto ray=requested>1.e-9?reach*(1./requested):unit(previous).value_or(Vec3{0,0,-1});
    auto project=[&](Vec3 v){return v-ray*dot(ray,v);};
    auto bend=project(unit(pole).value_or(Vec3{}));
    if(dot(bend,bend)<1.e-8){
        bend=project(previous);
        if(dot(bend,bend)<1.e-16)
            bend=cross(ray,std::abs(ray.y)<.8?Vec3{0,1,0}:Vec3{1,0,0});
    }
    const double d=std::clamp(requested,std::max(std::abs(a-b),1.e-9),span);
    const double along=std::clamp(.5*(d+(a-b)/d*span),-a,a);
    const double height=std::sqrt(std::max(0.,(a-along)*(a+along)));
    const auto elbow=shoulder+ray*along+bend*(height/length(bend));
    return ArmReach{elbow,shoulder+ray*d,requested!=d};
}
}
