#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::render {
// Frame height at the focus plane is 2*u*tanHalfY. From similar
// triangles the sensor is v behind the lens. The diameter of the
// entrance pupil is f/N, where 1/f = 1/u + 1/v. The radius at
// depth z is infinity_radius * |1-u/z|. All distances in metres.
struct Lens {
    double focus, tanHalfY, fNumber;
    double filmHeight=.024;

    double infinity_radius(unsigned pixelHeight) const {
        if (!pixelHeight || !std::isfinite(focus) || !std::isfinite(tanHalfY) ||
            !std::isfinite(fNumber) || !std::isfinite(filmHeight) ||
            focus<=0 || tanHalfY<=0 || fNumber<=0 || filmHeight<=0)
            throw std::invalid_argument("Invalid lens geometry");
        const double v=filmHeight/(2.*tanHalfY);
        const double f=1./(1./focus+1./v);
        return (.5*f/fNumber)*(v/focus)*(pixelHeight/filmHeight);
    }
};
}
