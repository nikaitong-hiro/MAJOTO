#include "Renderer/Iris.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace ge::render {
float IrisVertex::pack(double aperture)const{
    auto quant=[](double x,unsigned levels){
        if(!std::isfinite(x))throw std::invalid_argument("invalid eye parameter");
        return static_cast<unsigned>(std::round(std::clamp(x,0.,1.)*levels));
    };
    const auto xy=quant(.5*x+.5,511)|(quant(.5*y+.5,511)<<9);
    return -float(1u+xy+(quant(aperture,63)<<18));
}

std::vector<IrisVertex> iris_map(std::span<const math::Vec3> rest,
    std::span<const std::uint32_t> triangles,std::span<const std::uint32_t> gaze,double midline){
    if(!std::isfinite(midline)||triangles.size()%3||rest.size()>UINT32_MAX)
        throw std::invalid_argument("invalid eye topology");
    using Index=std::uint32_t;
    std::vector<Index> parent(rest.size());
    std::iota(parent.begin(),parent.end(),0u);
    std::vector<unsigned char> flags(rest.size());
    for(auto v:gaze)flags.at(v)=1;
    auto root=[&](Index v){
        while(parent[v]!=v){
            parent[v]=parent[parent[v]];
            v=parent[v];
        }
        return v;
    };
    std::vector<Index> active;
    for(std::size_t i=0;i<triangles.size();++i){
        Index v=triangles[i];
        if(!(flags.at(v)&2)){active.push_back(v);flags[v]|=2;}
        if(i%3){
            Index a=root(v),b=root(triangles[i-1]);
            if(a!=b)parent[std::max(a,b)]=std::min(a,b);
        }
    }
    struct Patch{
        double left{},right{},bottom{},top{};
        unsigned count{},moving{};
        double area()const{return (right-left)*(top-bottom);}
    };
    // Keep the table proportional to the eye material, not the full body.
    std::vector<Index> slots(rest.size(),UINT32_MAX);
    std::vector<Patch> patches;
    for(auto v:active){
        auto p=rest[v];
        if(!std::isfinite(p.x)||!std::isfinite(p.y))throw std::invalid_argument("invalid iris point");
        auto& s=slots[root(v)];
        if(s==UINT32_MAX){
            s=static_cast<Index>(patches.size());
            patches.push_back({p.x,p.x,p.y,p.y});
        }
        auto& c=patches[s];
        c.left=std::min(c.left,p.x);c.right=std::max(c.right,p.x);
        c.bottom=std::min(c.bottom,p.y);c.top=std::max(c.top,p.y);
        ++c.count;c.moving+=flags[v]&1;
    }
    std::array<Index,2> best{UINT32_MAX,UINT32_MAX};
    for(Index i=0;i<patches.size();++i){
        const auto& p=patches[i];
        if(p.moving<=p.count/2 || !(p.area()>0.) || !std::isfinite(p.area()) ||
           (p.left<=midline&&p.right>=midline))continue;
        auto& winner=best[p.left>midline];
        if(winner==UINT32_MAX||p.area()>patches[winner].area())winner=i;
    }
    std::vector<IrisVertex> result;
    for(auto v:active){
        const auto id=slots[root(v)];
        const auto& p=patches[id];
        const unsigned side=p.left>midline;
        if(id!=best[side])continue;
        result.push_back({v,side,float(2.*((rest[v].x-p.left)/(p.right-p.left))-1.),
                                 float(2.*((rest[v].y-p.bottom)/(p.top-p.bottom))-1.)});
    }
    return result;
}
}
