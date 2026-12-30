#pragma once
#include "Core/Math.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace ge::render {
// Local head-space XY is right/up. Side 0 lies at x < midline.
// One value for an unused floating-point vertex channel. Negative values
// identify the iris and encode two coordinates plus the current lid aperture.
struct IrisVertex {
    std::uint32_t index{},side{};
    float x{},y{};
    [[nodiscard]] float pack(double aperture)const;
};
// Select the largest connected gaze-driven patch on each side. The eye
// material can also contain lashes, brows and small separate painted glints.
[[nodiscard]] std::vector<IrisVertex> iris_map(std::span<const math::Vec3> rest,
    std::span<const std::uint32_t> triangles,std::span<const std::uint32_t> gaze,double midline);
}
