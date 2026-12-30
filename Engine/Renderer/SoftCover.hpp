#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>

namespace ge::render {
// Small dynamic occluder in the receiver's coordinate system. The lamp
// direction points from the receiver to the centre of a distant disc.
// The linear width of the transition increases with blocker separation.
class SoftCover {
    math::Vec3 centre_;
    double radius_;
public:
    SoftCover(math::Vec3 centre,double radius):centre_(centre),radius_(radius){}
    [[nodiscard]] double sample(math::Vec3 receiver,math::Vec3 unitLamp,double spread=.25)const noexcept{
        const auto delta=centre_-receiver;
        const double depth=dot(delta,unitLamp);
        if(!(depth>0.&&radius_>0.&&spread>=0.))return 0.;
        const double penumbra=.32*radius_+spread*depth;
        const double outer=radius_+penumbra;
        const auto across=delta-unitLamp*depth;
        const double r2=dot(across,across);
        if(!(r2<outer*outer))return 0.;
        const double t=std::min(1.,(outer-std::sqrt(r2))/(2.*penumbra));
        const double density=std::min(1.,radius_/penumbra);
        const double fade=std::min(1.,depth/radius_);
        return t*t*(3.-2.*t)*density*density*fade*fade*(3.-2.*fade);
    }
};
}
