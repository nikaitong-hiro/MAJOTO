#pragma once
#include "Core/Math.hpp"
#include <vector>

namespace ge::render {
// Local, orthographic light projection. Positions, extent and distances are in metres.
// Alpha is optional, row-major RGBA8. UVs wrap as for a tiled cutout material.
struct CoverVertex { math::Vec3 position; double u{},v{}; };
struct Cutout {
    std::span<const std::uint8_t> rgba{};
    unsigned width{},height{};
    double threshold=.28;
};
struct CoverLight {
    math::Vec3 centre{},direction{0,0,-1}; // towards the source
    double half_extent=.22, bias=.003, reach=.18;
    unsigned resolution=192;
};
// Fraction of a small area source occluded at each input vertex. Only indices
// in casters can block the light. Outside the projection the result is zero.
std::vector<float> local_cover(std::span<const CoverVertex> vertices,
                               std::span<const std::uint32_t> casters,
                               const CoverLight& lamp,const Cutout& mask={});
}
