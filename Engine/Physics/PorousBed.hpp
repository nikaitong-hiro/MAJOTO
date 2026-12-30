#pragma once
#include "WetPatch.hpp"
#include "SoilBed.hpp"

namespace ge::physics::water {
// Game-scale upper soil layer. Stored water and mobile sediment are
// equivalent depths in metres. Transfer accounts and diagnostics use m^3.
// No borrowed pointers: a trial snapshot can be deep-copied and resumed.
class PorousBed {
    static_assert(WetPatch::cell==SoilBed::dx);
    static constexpr double area=WetPatch::area;
    struct Cell { double water{},travel{}; };
    int width,height,x0,z0;
    std::vector<Cell> cells;
    double taken{},returned{};
    static int origin(double x){
        if(!(std::abs(x)<9.e6&&x==std::round(x/SoilBed::dx)*SoilBed::dx))
            throw std::invalid_argument("water patch must align with soil samples");
        return int(x/SoilBed::dx);
    }
    void check(const WetPatch& p)const{
        if(!p.coupled_||p.nx()!=width||p.nz()!=height||
           p.x(0)!=x0*SoilBed::dx||p.z(0)!=z0*SoilBed::dx)
            throw std::invalid_argument("wrong water patch for soil layer");
    }
public:
    // Accelerated demonstration rates, not a calibrated soil survey.
    static constexpr double storage=.014,intake=.00125,fall=.007;
    struct Volume {
        double held{},lifted{},suspended{},air{},settled{},escaped{};
        double waterError{},solidError{},sprayError{};
    };
    explicit PorousBed(WetPatch& p):width(p.nx()),height(p.nz()),x0(origin(p.x(0))),z0(origin(p.z(0))),
        cells(std::size_t(width)*height){
        if(p.coupled_)throw std::invalid_argument("duplicate wet soil attachment");
        p.coupled_=true;
    }
    double saturation(const WetPatch& p,double x,double z)const{
        check(p);
        return p.contains(x,z)?cells[p.row(z)*width+p.col(x)].water/storage:0.;
    }
    void stir(const WetPatch& p,double x,double z,double travel){
        check(p);
        if(!(travel>=0.&&std::isfinite(travel)))throw std::invalid_argument("bad disturbance");
        if(p.contains(x,z)){
            auto& a=cells[p.row(z)*width+p.col(x)];
            a.travel=std::min(.5,a.travel+travel);
        }
    }
    // Called immediately after advection. A locked surface can soak up
    // water but keeps dry fines in its column until they can be accepted.
    void advance(WetPatch& p,SoilBed& ground,double dt,bool writing){
        check(p);WetPatch::requireStep(dt);
        for(int j=0;j<height;++j)for(int i=0;i<width;++i){
            auto& a=cells[j*width+i];
            auto& c=p.grid_.at(i,j);
            const double work=std::exchange(a.travel,0.);
            const double into=p.take(c,intake*dt*(1.-a.water/storage));
            a.water+=into/area;
            p.book_.infiltrated+=into;
            if(!writing)continue;
            const double speed2=c.h>1.e-7?(c.qx*c.qx+c.qz*c.qz)/(c.h*c.h):0.;
            if(c.h>.0001&&c.s<.05*c.h&&(work>0.||speed2>.0625)){
                const double loosen=.0015*work+dt*.0004*std::max(0.,std::sqrt(speed2)-.25);
                // Only the footprint may cut into the substrate. Flow alone
                // can lift loose banks and earlier deposits.
                const double dv=ground.entrain(x0+i,z0+j,area*std::min(loosen,.05*c.h-c.s),
                                               work>0.?.158:0.);
                taken+=dv;c.s+=dv/area;
            }
            if(c.s>0.){
                const double fraction=c.h<=1.e-7?1.:
                    std::min(1.,fall*dt/std::max(.001,c.h))/(1.+6.*speed2);
                const double dv=ground.settle(p.x(i),p.z(j),area*c.s*fraction,true);
                returned+=dv;c.s-=dv/area;
            }
        }
    }
    Volume summary(const WetPatch& p)const{
        check(p);
        Volume v{};
        for(const auto& a:cells)v.held+=a.water*area;
        for(const auto& a:p.grid_.cells())v.suspended+=a.s*area;
        for(const auto& a:p.parcels())v.air+=a.fines;
        const auto& l=p.ledger();
        v.lifted=taken;v.settled=returned;v.escaped=l.siltOutlet+l.siltOutside;
        v.waterError=l.infiltrated-v.held;
        v.solidError=taken-returned-v.suspended-v.air-v.escaped;
        v.sprayError=l.siltLaunch-l.siltReturn-l.siltOutside-v.air;
        return v;
    }
};
}
