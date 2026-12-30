#include "Thermal.hpp"
#include <cmath>
#include <stdexcept>

namespace ge::physics::thermal {
namespace {
void require(bool ok){
    if(!ok)throw std::invalid_argument("Invalid thermal state or boundary condition");
}
bool valid(double x){return std::isfinite(x)&&x>=0.;}
void validate(Flux f){
    require(valid(f.watts)&&valid(f.ambientK)&&valid(f.wattsPerK));
}
}
double equilibrium(Flux f){
    validate(f);require(f.wattsPerK>0.);
    const double k=f.ambientK+f.watts/f.wattsPerK;
    require(valid(k));return k;
}
Transfer advance(Body& b, Flux f, double seconds){
    validate(f);
    require(valid(seconds)&&valid(b.kelvin)&&valid(b.joulesPerK)&&b.joulesPerK>0.);
    if(seconds==0.)return {};
    const double input=f.watts*seconds;
    const double delta=f.wattsPerK==0.?input/b.joulesPerK:
        (equilibrium(f)-b.kelvin)*-std::expm1(-seconds*f.wattsPerK/b.joulesPerK);
    const double k=b.kelvin+delta, stored=delta*b.joulesPerK;
    require(valid(k)&&valid(input)&&std::isfinite(stored)&&std::isfinite(input-stored));
    b.kelvin=k;
    return {stored,input-stored};
}
}
