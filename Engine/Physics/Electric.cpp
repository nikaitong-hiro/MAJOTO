#include "Electric.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ge::physics::electric {
namespace {
void check(bool ok){if(!ok)throw std::invalid_argument("Invalid DC circuit");}
bool valid(double value,double max){return std::isfinite(value)&&std::abs(value)<=max;}
}
Supply solve(std::span<const Generator> sources,double conductance){
    check(sources.size()<=4 && valid(conductance,10000.) && conductance>0.);
    Supply s;
    double low=0.,high=0.;
    for(auto g:sources){
        check(valid(g.volts,1.e4)&&g.volts>=0. && valid(g.resistance,1.e6)&&g.resistance>=1.e-6 &&
              valid(g.limit,1.e5)&&g.limit>=0.);
        if(g.volts>0. && g.limit>0.){++s.online;high=std::max(high,g.volts);}
    }
    // A blocking diode prevents reverse current into a stopped generator.
    auto branch=[](Generator g,double v){return std::clamp((g.volts-v)/g.resistance,0.,g.limit);};
    if(!s.online)return s;
    for(int i=0;i<56;++i){
        double v=(low+high)*.5,amps=0.;
        for(auto g:sources)amps+=branch(g,v);
        if(amps>v*conductance)low=v;else high=v;
    }
    s.voltage=(low+high)*.5;
    for(size_t i=0;i<sources.size();++i){
        const auto g=sources[i];auto& a=s.amps[i];a=branch(g,s.voltage);
        s.current+=a;s.lineLossW+=a*a*g.resistance;
    }
    s.loadW=s.current*s.voltage;
    return s;
}
}
