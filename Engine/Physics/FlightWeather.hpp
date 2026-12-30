#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

namespace ge::physics {
// Horizontal velocity in world coordinates (+X east, -Z north), m/s.
// surface and aloft are means, gust is a per-axis amplitude. All oscillators
// use integer harmonics, so the same finite clock can be stored and replayed.
struct FlightWeather {
    math::Vec3 surface,aloft,gust;
    double layerHeight;
    static constexpr unsigned rate=120,cycle=120*rate;
    math::Vec3 sample(double height,std::uint64_t tick)const{
        if(!std::isfinite(height)||!std::isfinite(layerHeight)||!(layerHeight>0.)||
           surface.y!=0.||aloft.y!=0.||gust.y!=0.)
            throw std::invalid_argument("invalid horizontal weather layer");
        const double t=std::clamp(height/layerHeight,0.,1.);
        const double u=t*t*(3.-2.*t);
        const double a=(tick%cycle)*(2.*std::numbers::pi/cycle);
        // Two longer gust envelopes plus light chop near 3.3 and 7.6 rad/s.
        const double side=.58*std::sin(7.*a)+.28*std::sin(19.*a)+.14*std::sin(63.*a);
        const double along=.60*std::sin(5.*a)+.30*std::sin(13.*a)+.10*std::sin(145.*a);
        const auto flow=surface*(1.-u)+aloft*u+math::Vec3{gust.x*side,0.,gust.z*along};
        if(!(std::hypot(flow.x,flow.z)<=30.))throw std::invalid_argument("wind out of range");
        return flow;
    }
};
}
