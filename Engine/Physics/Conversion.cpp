#include "Substance.hpp"
#include <cmath>
#include <stdexcept>
namespace ge::physics::matter {
Conversion convert(Conversion p,double elapsed){
    for(double x:{p.originalKg,p.convertedKg,p.chemicalJ,p.sensibleJ,elapsed})
        if(!std::isfinite(x)||x<0.||x>1.e12)throw std::invalid_argument("invalid indicator");
    const double fraction=-std::expm1(-.25*elapsed);
    const double mass=p.originalKg*fraction,heat=p.chemicalJ*fraction;
    return {p.originalKg-mass,p.convertedKg+mass,p.chemicalJ-heat,p.sensibleJ+heat};
}
}
