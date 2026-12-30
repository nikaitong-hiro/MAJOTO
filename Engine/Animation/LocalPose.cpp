#include "Animation/LocalPose.hpp"
#include <cmath>
#include <stdexcept>
namespace ge::animation {
using namespace math;
namespace {
bool valid(Vec3 v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
}
LocalPose::LocalPose(Vec3 centre,Vec3 right,Vec3 up,Vec3 radii,Vec3 delta)
    :centre_(centre),delta_(delta){
    auto x=unit(right),vertical=unit(up);
    if(!valid(centre)||!valid(delta)||!valid(radii)||!valid(right)||!valid(up)||
       !x||!vertical||!valid(*x)||!valid(*vertical)||std::abs(dot(*x,*vertical))>1e-4||
       radii.x<1e-6||radii.y<1e-6||radii.z<1e-6)
        throw std::invalid_argument("invalid local pose frame");
    auto z=unit(cross(*x,*vertical));
    if(!z)throw std::invalid_argument("invalid local pose axes");
    inverseX_=*x*(1./radii.x);
    inverseY_=cross(*z,*x)*(1./radii.y);
    inverseZ_=*z*(1./radii.z);
    // For w=(1-r^2)^2, max |dw/dr|=8/(3 sqrt(3)). Limiting normalized
    // offset to 0.55 bounds the Jacobian determinant away from zero.
    const Vec3 amount{dot(delta,inverseX_),dot(delta,inverseY_),dot(delta,inverseZ_)};
    if(!(dot(amount,amount)<=.55*.55))throw std::invalid_argument("local pose would risk folding");
}
bool LocalPose::apply(Vec3& point,Vec3& normal)const noexcept{
    if(delta_==Vec3{})return false;
    const Vec3 p=point-centre_;
    const double x=dot(p,inverseX_),y=dot(p,inverseY_),z=dot(p,inverseZ_);
    const double t=1.-(x*x+y*y+z*z);
    if(!(t>0.))return false;
    const auto grad=(inverseX_*x+inverseY_*y+inverseZ_*z)*(-4.*t);
    const double det=1.+dot(grad,delta_);
    auto transported=unit(normal-grad*(dot(delta_,normal)/det));
    if(!transported||!valid(*transported))return false;
    point=point+delta_*(t*t);
    normal=*transported;
    return true;
}
}
