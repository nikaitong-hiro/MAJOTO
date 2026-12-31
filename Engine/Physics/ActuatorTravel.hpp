#pragma once
#include <algorithm>
#include <cmath>

namespace ge::physics {
// A reversible time axis shared by the solver, the exterior rig and remote
// clients. The two gear groups start lowering together. On raising, the
// shorter track waits until both have the same time left to run.
struct ActuatorTravel {
    double noseSeconds,mainSeconds,flapSeconds;
    constexpr double cycle()const{return std::max(noseSeconds,mainSeconds);}
    constexpr double nose(double extension)const{
        return std::clamp(extension*cycle()/noseSeconds,0.,1.);
    }
    constexpr double main(double extension)const{
        return std::clamp(extension*cycle()/mainSeconds,0.,1.);
    }
    constexpr bool valid()const{
        return noseSeconds>0.&&mainSeconds>0.&&flapSeconds>0.&&
               noseSeconds<300.&&mainSeconds<300.&&flapSeconds<300.;
    }
    // Snap only roundoff at a stop (important for exact lock and save checks).
    static constexpr double step(double from,double to,double delta){
        const double d=to-from;
        return std::abs(d)<=delta+1.e-12?to:from+std::clamp(d,-delta,delta);
    }
};
}
