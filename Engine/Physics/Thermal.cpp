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
bool CircuitState::valid()const{
    return (lineK==0.&&deviceK==0.)||
           (lineK>0.&&lineK<=2000.&&deviceK>0.&&deviceK<=2000.);
}
CircuitTransfer advance(CircuitState& state,CircuitBoundary b,double seconds){
    require(state.valid()&&valid(b.airSpeed)&&valid(b.airK)&&b.airK>0.&&
            valid(b.compartmentK)&&b.compartmentK>0.&&valid(b.lineW)&&valid(b.deviceW)&&valid(seconds));
    if(seconds==0.)return {};
    // Game calibration in J/K and W/K, independent of the aircraft geometry.
    Body line{state.initialized()?state.lineK:b.airK,44.};
    Body device{state.initialized()?state.deviceK:b.compartmentK,180.};
    const auto wire=advance(line,{b.lineW,b.airK,b.lineCooling()},seconds);
    const auto unit=advance(device,{b.deviceW,b.compartmentK,4.5},seconds);
    const CircuitState next{line.kelvin,device.kelvin};
    require(next.valid()&&next.initialized());
    state=next;
    return {wire,unit};
}
}
