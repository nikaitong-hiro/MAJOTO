#pragma once
#include "Core/Math.hpp"

namespace ge::animation {
struct ArmReach {
    math::Vec3 elbow,wrist;
    bool limited;
};
// Local metres. A pole is a direction from the shoulder, not a point.
// Near a pole singularity retain the projected bend of the supplied pose.
[[nodiscard]] std::optional<ArmReach> reach_arm(
    math::Vec3 shoulder,math::Vec3 previousElbow,math::Vec3 target,
    math::Vec3 pole,double upperLength,double forearmLength);
}
