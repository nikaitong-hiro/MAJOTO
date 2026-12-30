#pragma once
#include "VolumeWake.hpp"

namespace ge::physics {
// Fixed-time diagnostics for a stationary body. These are sample statistics,
// not an extrapolation to zero grid spacing or a turbulence model.
struct VolumeBalance {
    using W=VolumeWake;
    using S=W::S;
    using F=S::F;
    using V=F::V;
    static constexpr int segment=192,parts=5,duration=parts*segment;
    struct Result {
        W::Check recent{};
        std::array<double,parts> blocks{};
        F::Loads mean{};
        double axial{},rms{},spread{};
        int begin{},end{};
        bool complete{},flushed{},quiet{};
    };
    static bool finite(V a){return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z);}
    static Result read(std::span<const S::Record> h,const W::Section& sec,V wind,
                       double maxSpread=.03,double maxRms=.05){
        if(!finite(wind)||!std::isfinite(sec.speed)||!std::isfinite(sec.length)||
           !(sec.dynamicPressure>0.&&std::isfinite(sec.dynamicPressure)&&
             sec.area>0.&&std::isfinite(sec.area)))throw std::invalid_argument("invalid reference");
        Result r{};
        r.recent=W::recent(h,sec,wind,{segment/3,maxSpread,maxRms});
        if(h.size()<duration+1)return r;
        auto a=h.last(duration+1);
        r.begin=a.front().ms;r.end=a.back().ms;
        if(r.begin<0)throw std::invalid_argument("invalid balance time");
        V direction=wind*(1./sec.speed);
        auto scalar=[&](int j){
            const auto& x=a[j];
            const auto& l=x.impulse;
            const double v=dot(l.force(),direction);
            if(x.ms!=std::int64_t(r.begin)+j||!finite(l.pressure)||!finite(l.viscous)||
               !finite(l.torque)||!std::isfinite(v)||!std::isfinite(l.watts)||
               !finite(l.positiveFaces)||!finite(l.negativeFaces)||!finite(l.faceAdjust))
                throw std::invalid_argument("invalid integrated load trace");
            return v;
        };
        double previous=scalar(0),m2=0.;
        for(int j=1;j<=duration;j++){
            const double next=scalar(j);
            const double force=(next-previous)*1000.;
            r.blocks[(j-1)/segment]+=force/segment;
            const double d=force-r.axial;
            r.axial+=d/j;
            m2+=d*(force-r.axial);
            previous=next;
        }
        r.mean=(a.back().impulse+a.front().impulse*(-1.))*(1000./duration);
        const auto [lo,hi]=std::minmax_element(r.blocks.begin(),r.blocks.end());
        const double denominator=std::max(std::abs(r.axial),1.e-12);
        r.rms=std::sqrt(std::max(0.,m2/duration))/denominator;
        r.spread=(*hi-*lo)/denominator;
        if(!std::isfinite(m2)||!std::isfinite(r.axial)||!std::isfinite(r.spread)||
           !std::isfinite(r.rms)||!finite(r.mean.force())||!finite(r.mean.torque)||
           !finite(r.mean.pressure)||!finite(r.mean.viscous)||!std::isfinite(r.mean.watts)||
           !finite(r.mean.positiveFaces)||!finite(r.mean.negativeFaces)||!finite(r.mean.faceAdjust))
            throw std::invalid_argument("nonfinite balance");
        r.complete=true;
        r.flushed=r.begin>=sec.transitMs();
        r.quiet=r.flushed&&r.axial>1.e-12&&r.spread<=maxSpread&&r.rms<=maxRms;
        return r;
    }
};
}
