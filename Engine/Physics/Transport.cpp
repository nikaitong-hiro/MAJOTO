#include "Process.hpp"

namespace ge::physics::exhibit {
Stream transport(std::uint64_t tick,std::uint32_t seed,bool screen,unsigned detectorSlot){
    if(detectorSlot>10)throw std::invalid_argument("Detector position outside game board");
    Stream out{};
    // Kinematic point markers on an abstract display board. Intersect a screen and a
    // pickup plane analytically so a long catch-up cannot skip either one.
    const double end=1.2+.3*detectorSlot;
    for(unsigned i=0;i<slots;++i){
        auto& p=out.markers[i];
        const double t=detail::event(tick,detail::offset(seed,i),0).progress;
        const double lane=double((i*7+seed%13)%13)-6.;
        p.z=(double(i%5)-2.)*.18;
        auto height=[lane](double x){return 1.9+lane*(.105+.023*(x+4.6));};
        p.x=-4.6+13.*t;
        if(screen&&p.x>=-1.&&height(-1.)<2.15){
            p.x=-1.;p.status=Marker::Status::blocked;++out.blocked;
        }else if(p.x>=end&&height(end)>.8&&height(end)<3.){
            p.x=end;p.status=Marker::Status::observed;++out.observed;
        }else if(p.x>4.8){
            p.x=4.8;p.status=Marker::Status::missed;++out.missed;
        }else ++out.moving;
        p.y=height(p.x);
    }
    return out;
}
}
