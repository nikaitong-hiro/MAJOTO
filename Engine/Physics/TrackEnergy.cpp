#include "TrackEnergy.hpp"

namespace ge::physics {
TrackEnergy TrackEnergy::measure(const TrackWork& work,const std::array<double,2>& drive,
                                 const std::array<double,2>& environment,double removedJ){
    if(!(removedJ>=0.)||!std::isfinite(removedJ))throw std::invalid_argument("invalid stop energy");
    TrackEnergy out;
    out.external=work.externalJ;
    for(int side=0;side<2;++side){
        out.motor[side]=work.driveDistance[side]*drive[side];
        out.external+=work.driveDistance[side]*environment[side];
    }
    out.brake=work.brakeJ;
    out.slip=work.slipJ;
    out.rolling=work.rollingJ;
    out.stop=removedJ;
    out.delta=work.deltaJ-removedJ;
    return out;
}
void TrackEnergy::add(const TrackEnergy& other,double fraction){
    for(int side=0;side<2;++side){
        motor[side]+=other.motor[side]*fraction;
        brake[side]+=other.brake[side]*fraction;
    }
    external+=other.external*fraction;
    slip+=other.slip*fraction;
    rolling+=other.rolling*fraction;
    stop+=other.stop*fraction;
    delta+=other.delta*fraction;
}
void TrackMeter::record(const TrackEnergy& sample,double seconds){
    if(!(seconds>0.&&seconds<=period)||!std::isfinite(sample.residual())||
       sample.brake[0]<0.||sample.brake[1]<0.||sample.slip<0.||sample.rolling<0.||sample.stop<0.)
        throw std::invalid_argument("invalid track energy sample");
    total_.add(sample);
    const double remaining=period-elapsed_;
    if(seconds+1.e-12<remaining){
        partial_.add(sample);
        elapsed_+=seconds;
        return;
    }
    const double overflow=std::max(0.,seconds-remaining);
    const double carry=overflow/seconds;
    partial_.add(sample,1.-carry);
    last_=partial_;
    ready_=true;
    partial_={};
    partial_.add(sample,carry);
    elapsed_=overflow;
}
}
