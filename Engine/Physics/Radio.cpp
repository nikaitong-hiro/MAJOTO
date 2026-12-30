#include "Radio.hpp"
#include <cmath>
#include <numbers>
#include <stdexcept>
namespace ge::physics::radio {
constexpr double speed=299792458.;
Carrier tune(double hz,double drive){
    if(!(hz>0.&&hz<=1.e12&&drive>=0.&&drive<=1.&&std::isfinite(speed/hz)))
        throw std::invalid_argument("Invalid RF carrier");
    return {hz,speed/hz,drive};
}
double Echo::magnitude() const{return std::hypot(inPhase,quadrature);}
Echo propagate(Carrier c,double metres,double amplitude){
    if(!(metres>=0.&&metres<=1.e9&&amplitude>=0.&&std::isfinite(amplitude))||
       tune(c.hz,c.drive).wavelengthM!=c.wavelengthM)throw std::invalid_argument("Invalid RF path");
    const double delay=2.*metres/speed;
    const double phase=-2.*std::numbers::pi*std::remainder(delay*c.hz,1.);
    const double scale=c.drive*amplitude;
    return {delay,scale*std::cos(phase),scale*std::sin(phase)};
}
}
