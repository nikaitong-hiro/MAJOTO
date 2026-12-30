#pragma once
#include "VolumeStudy.hpp"
#include <limits>

namespace ge::physics {
// Axial projected area of the actual staircase mask. Capture once per
// geometry for diagnostics. Oblique winds require a different projection.
struct VolumeWake {
    using S=VolumeStudy;
    using F=S::F;
    struct Section {
        int axis{};
        double speed{},area{},length{},blockage{},dynamicPressure{};
        double coefficient(double meanN)const{return meanN/(area*dynamicPressure);}
        double transitMs()const{return length*1000./speed;}
    };
    static Section section(const F& flow){
        const auto& p=flow.config();
        auto a=p.air.v;
        if(a.y!=0.||(a.x!=0.)==(a.z!=0.))throw std::invalid_argument("axial wind required");
        const int axis=a.x?0:2,across=2-axis;
        int hit=0;
        F::I i{};
        for(i[1]=0;i[1]<p.cells[1];i[1]++)for(i[across]=0;i[across]<p.cells[across];i[across]++)
            for(i[axis]=0;i[axis]<p.cells[axis];i[axis]++)
                if(flow.solid(i)){hit++;break;}
        if(!hit)throw std::invalid_argument("empty flow section");
        const double v=std::abs(axis==0?a.x:a.z);
        return {axis,v,hit*p.dx*p.dx,p.cells[axis]*p.dx,
              double(hit)/(p.cells[across]*p.cells[1]),.5*p.air.rho*v*v};
    }
    struct Limits {
        int span=64;
        double spread=.03,rms=.05;
    };
    struct Check {
        std::array<double,3> blocks{};
        double mean{},rms{},spread{};
        int begin{},end{};
        bool complete{},flushed{},quiet{};
    };
    // Endpoints specify impulse at exact integral milliseconds. Three disjoint
    // blocks are compared only after one freestream transit of the domain.
    // A quiet recent load is not evidence of grid or physical convergence.
    static Check recent(std::span<const S::Record> history,const Section& sec,F::V velocity,Limits limits){
        Check out{};
        const int span=limits.span;
        if(span<1||span>60000||!(limits.spread>=0.&&limits.spread<=1.&&limits.rms>=0.&&limits.rms<=1.)||
           !(sec.speed>0.&&sec.length>0.)||(sec.axis!=0&&sec.axis!=2)||
           velocity.y!=0.||std::abs(sec.axis==0?velocity.x:velocity.z)!=sec.speed||
           (sec.axis==0?velocity.z:velocity.x)!=0.)throw std::invalid_argument("invalid wake window");
        if(history.size()<size_t(3*span+1))return out;
        auto tail=history.last(3*span+1);
        out.begin=tail.front().ms;out.end=tail.back().ms;
        auto scalar=[&](int k){
            const auto& r=tail[k];
            if(out.begin<0||r.ms!=int64_t(out.begin)+k)throw std::invalid_argument("nonuniform history");
            double value=dot(velocity,r.impulse.force())/sec.speed;
            if(!std::isfinite(value))throw std::invalid_argument("bad impulse");
            return value;
        };
        double m2=0,previous=scalar(0);
        for(int j=1;j<=3*span;j++){
            const double next=scalar(j),sample=(next-previous)*1000.;
            if(!std::isfinite(sample))throw std::invalid_argument("bad force");
            previous=next;
            out.blocks[(j-1)/span]+=sample/span;
            const double d=sample-out.mean;
            out.mean+=d/j;
            m2+=d*(sample-out.mean);
        }
        const auto [low,high]=std::minmax_element(out.blocks.begin(),out.blocks.end());
        // A near-zero signal has no meaningful relative spread.
        const double denom=std::max(1.e-12,std::abs(out.mean));
        out.rms=std::sqrt(std::max(0.,m2/(3*span)))/denom;
        out.spread=(*high-*low)/denom;
        out.complete=true;
        out.flushed=out.begin>=sec.transitMs();
        out.quiet=out.flushed&&out.mean>1.e-12&&out.rms<=limits.rms&&out.spread<=limits.spread;
        return out;
    }
};
}
