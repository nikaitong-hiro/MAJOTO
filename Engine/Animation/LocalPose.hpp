#pragma once
#include "Core/Math.hpp"

namespace ge::animation {
// Ellipsoidal displacement in the coordinate frame of a posed mesh. The
// caller supplies two perpendicular directions and the half-axes in metres.
class LocalPose final {
    math::Vec3 centre_,inverseX_,inverseY_,inverseZ_,delta_;
public:
    LocalPose(math::Vec3 centre,math::Vec3 right,math::Vec3 up,
              math::Vec3 radii,math::Vec3 delta);
    // Pass fresh skinned values for every draw. Returns false outside the
    // support or at zero weight. Transports normals by the inverse transpose.
    [[nodiscard]] bool apply(math::Vec3& point,math::Vec3& normal)const noexcept;
};
}
