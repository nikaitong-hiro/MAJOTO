#include "Footing.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ge::animation {
using namespace math;
namespace {
void check(bool ok){
    if(!ok)throw std::invalid_argument("invalid leg or terrain sample");
}
constexpr Vec3 up{0,1,0};
struct Link {
    double thigh,shin,lowest;
};
FootPose solve(const LegPose& leg,const Link& link,Vec3 target,Vec3 normal,double root,double lift){
    const auto hip=leg.hip+up*root;
    const auto reach=target-hip;
    const double d=length(reach);
    const auto ray=unit(reach).value_or(Vec3{0,-1,0});
    const double a=link.thigh,b=link.shin;
    const double radius=std::clamp(d,std::max(std::abs(a-b),1.e-8),a+b);
    const double along=(a*a-b*b+radius*radius)/(2.*radius);
    const double arc=std::sqrt(std::max(0.,a*a-along*along));
    // Keep the original bend when the pose is already feasible. As the leg
    // folds, favour the front of the character over an almost straight pole.
    Vec3 front{0,0,-1};
    auto project=[&](Vec3 v){return v-ray*dot(v,ray);};
    auto pole=unit(project(front)).value_or(up);
    const auto original=leg.knee-leg.hip;
    auto natural=unit(project(original)).value_or(pole);
    const double turn=std::atan2(dot(ray,cross(natural,pole)),dot(natural,pole));
    const double adjustment=std::abs((target.y-leg.ankle.y)-root);
    const double blend=std::min(1.,std::sqrt(adjustment/.009));
    const auto bend=Quaternion::axis_angle(ray,turn*blend).rotate(natural);
    return {hip+ray*along+bend*arc,hip+ray*radius,normal,lift,std::abs(d-radius)>1.e-8};
}
}
std::optional<Vec3> fabric_contact(Vec3 p,const HeightSampler& sample){
    check(sample&&std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z));
    auto h=sample(p.x,p.z);
    if(!h)return {};
    check(std::isfinite(*h));
    // The compliant part of the contact keeps thin folds from collapsing
    // onto an identical height. The response has a continuous first derivative.
    constexpr double skin=.003,band=.016,r=.035;
    const double depth=*h+skin-p.y;
    if(depth<=-band)return {};
    const double push=depth>=band?depth:(depth+band)*(depth+band)/(4.*band);
    auto slope=[&](double x,double z){
        auto plus=sample(p.x+x,p.z+z),minus=sample(p.x-x,p.z-z);
        if(!plus||!minus)return 0.;
        check(std::isfinite(*plus)&&std::isfinite(*minus));
        return (*plus-*minus)/(2.*r);
    };
    Vec3 direction{-slope(r,0),1.,-slope(0,r)};
    auto q=p+direction*(push/dot(direction,direction));
    auto final=sample(q.x,q.z);
    if(!final)return Vec3{p.x,p.y+push,p.z};
    check(std::isfinite(*final));
    // Recheck at the displaced point; it can lie on a different triangle.
    q.y=std::max(q.y,*final+skin);
    return q;
}
std::optional<Footing> place_feet(const std::array<LegPose,2>& legs,const HeightSampler& sample,double weight){
    check(sample && weight>=0. && weight<=1.);
    auto height=[&](double x,double z){
        auto value=sample(x,z);
        if(value)check(std::isfinite(*value));
        return value;
    };
    auto datum=height(0.,0.);
    if(!datum)return {};
    std::array<Link,2> links;
    double floor=std::numeric_limits<double>::infinity();
    for(int i=0;i<2;++i){
        const auto& leg=legs[i];
        auto& l=links[i];
        l.thigh=length(leg.knee-leg.hip);l.shin=length(leg.ankle-leg.knee);
        check(!leg.shoe.empty()&&l.thigh>1.e-6&&l.shin>1.e-6&&std::isfinite(l.thigh+l.shin));
        l.lowest=std::numeric_limits<double>::infinity();
        for(auto point:leg.shoe){
            check(std::isfinite(point.x)&&std::isfinite(point.y)&&std::isfinite(point.z));
            l.lowest=std::min(l.lowest,point.y);
        }
        floor=std::min(floor,l.lowest);
    }
    Footing result;
    std::array<Vec3,2> targets,normals;
    double lower=-.27,upper=0.;
    for(int i=0;i<2;++i){
        const auto& leg=legs[i];
        const auto a=leg.ankle;
        // Average across the width of a shoe rather than switching normals
        // abruptly at a cell edge. Limit anatomical tilt to about 35 degrees.
        constexpr double span=.095;
        auto left=height(a.x-span,a.z),right=height(a.x+span,a.z);
        auto toe=height(a.x,a.z-span),heel=height(a.x,a.z+span);
        if(!left||!right||!toe||!heel)return {};
        const auto axis=unit(Vec3{*toe-*heel,0.,*right-*left});
        const auto angle=std::min(.61,std::atan2(std::hypot(*left-*right,*toe-*heel),2*span));
        auto tilt=Quaternion::axis_angle(axis.value_or(up),weight*angle);
        normals[i]=tilt.rotate(up);
        const double lift=links[i].lowest-floor;
        double offset=-std::numeric_limits<double>::infinity();
        for(auto p:leg.shoe){
            auto q=a+tilt.rotate(p-a);
            auto h=height(q.x,q.z);
            if(!h)return {};
            // The root already follows the geodetic ground. Never subtract
            // altitude from a jump; only the local relief contributes here.
            offset=std::max(offset,(*h-*datum)*weight+lift-q.y);
        }
        targets[i]=a+up*offset;
        const Vec3 delta=targets[i]-leg.hip;
        const auto reach=links[i].thigh+links[i].shin;
        const auto vertical=std::sqrt(std::max(0.,reach*reach-delta.x*delta.x-delta.z*delta.z));
        // A little flex keeps a descending leg off the straight-knee singularity.
        const double margin=std::min(.003,.1*std::abs(offset+floor));
        upper=std::min(upper,delta.y+vertical+floor-margin);
        lower=std::max(lower,delta.y-vertical+floor);
    }
    result.root_y=std::clamp(std::max(lower,upper),-.27,.20)-floor;
    for(int i=0;i<2;++i)
        result.feet[i]=solve(legs[i],links[i],targets[i],normals[i],result.root_y,links[i].lowest-floor);
    return result;
}
}
