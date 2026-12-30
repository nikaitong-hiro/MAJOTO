#pragma once
#include "Core/Math.hpp"
#include <functional>

namespace ge::animation {
// Distances are in metres, +Y is up and -Z points forward. The shoe samples
// are taken after animation, before terrain adjustment, in the same frame as
// the three joint centres. The spans only need to survive the call.
using HeightSampler=std::function<std::optional<double>(double x,double z)>;
struct LegPose {
    math::Vec3 hip,knee,ankle;
    std::span<const math::Vec3> shoe;
};
struct FootPose {
    math::Vec3 knee,ankle;
    math::Vec3 up{0,1,0};
    double lift{}; // clearance in the source animation, relative to the lower foot
    bool limited{};
};
struct Footing {
    std::array<FootPose,2> feet{};
    double root_y{}; // vertical translation of pelvis and upper body
};
// Projects both soles while preserving animated swing and segment lengths.
// A missing sample at a map boundary cancels the whole adjustment. No state
// survives between calls, so replaying a paused frame cannot advance the rig.
std::optional<Footing> place_feet(const std::array<LegPose,2>& legs,const HeightSampler& terrain,
                                  double weight=1.);
// One-sided projection for flexible vertices after their dynamics pass. A
// disengaged result means no correction, including outside surveyed terrain.
std::optional<math::Vec3> fabric_contact(math::Vec3 point,const HeightSampler& terrain);
}
