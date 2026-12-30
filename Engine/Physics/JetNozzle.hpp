#pragma once
#include "FixedWing.hpp"
#include <algorithm>
#include <array>

namespace ge::physics {
// Signed interpolation between native closed (-1), rest (0) and open (+1)
// tracks. This is a visual schedule, not an engine control or thrust model.
// Spool and actual reheat already include actuator lag and thermal protection.
struct JetNozzle {
    std::array<double,2> position{};
    static JetNozzle sample(const FixedWing& plane){
        JetNozzle n{};
        const int type=plane.type();
        if(!interceptor(type))return n;
        for(int j=0;j<2;++j){
            const auto& e=plane.engine(j+1);
            const double spool=std::clamp((e.spool-.26)/.67,0.,1.);
            const double dry=-(type==3?.97:.86)*spool*spool*(3.-2.*spool);
            const double ab=plane.failed||plane.starved()||e.offline?0.:e.reheat;
            const double open=ab*ab*(3.-2.*ab);
            n.position[j]=dry+(1.-dry)*open;
        }
        return n;
    }
};
}
