#include "Alternating.hpp"
#include <cmath>
#include <numbers>
#include <stdexcept>
namespace ge::physics::ac {
Reading solve(Circuit c){
    auto check=[](bool ok){if(!ok)throw std::invalid_argument("Invalid AC circuit");};
    for(double x:{c.sourceV,c.hz,c.ohm,c.henry,c.farad,c.wireOhm})check(x>=0.&&std::isfinite(x));
    check(c.hz>0.&&c.ohm>0.&&(c.phases==1||c.phases==3));
    const double omega=2.*std::numbers::pi*c.hz;
    const double x=omega*c.henry-(c.farad>0.?1./(omega*c.farad):0.);
    check(std::isfinite(x)&&std::isfinite(c.ohm+c.wireOhm));
    Reading out{};
    out.hz=c.hz;out.amps=c.sourceV/std::hypot(c.ohm+c.wireOhm,x);
    out.phaseV=out.amps*std::hypot(c.ohm,x);
    out.lineV=out.phaseV*(c.phases==3?std::sqrt(3.):1.);
    const double sum=c.phases*out.amps*out.amps;
    out.realW=sum*c.ohm;out.reactiveVar=sum*x;out.lineLossW=sum*c.wireOhm;
    out.apparentVA=std::hypot(out.realW,out.reactiveVar);
    out.powerFactor=out.apparentVA>0.?out.realW/out.apparentVA:0.;
    out.lagRad=std::atan2(x,c.ohm);
    if(c.phases==3){
        constexpr double turn=2.*std::numbers::pi/3.;
        out.phaseAngles={0.,-turn,turn};
    }
    check(std::isfinite(out.lineV)&&std::isfinite(out.apparentVA)&&std::isfinite(out.lineLossW));
    return out;
}
}
