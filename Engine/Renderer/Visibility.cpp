#include "Visibility.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace ge::render {
namespace {
using namespace math;
bool bounded(Vec3 p){
    return std::max({std::abs(p.x),std::abs(p.y),std::abs(p.z)})<=1.e6 &&
           std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z);
}
double ramp(double a,double b,double x){
    const double t=std::clamp((x-a)/(b-a),0.,1.);
    return t*t*(3.-2.*t);
}
bool opaque(const Cutout& tex,double u,double v){
    if(tex.rgba.empty())return true;
    auto wrap=[](double x,unsigned size){return std::min(size-1,unsigned((x-std::floor(x))*size));};
    auto i=std::size_t(wrap(v,tex.height))*tex.width+wrap(u,tex.width);
    return tex.rgba[i*4+3]>=255.*tex.threshold;
}
}
std::vector<float> local_cover(std::span<const CoverVertex> vertices,
                              std::span<const std::uint32_t> casters,
                              const CoverLight& lamp,const Cutout& mask){
    if(casters.size()%3||!bounded(lamp.centre)||!bounded(lamp.direction)||
       !(lamp.half_extent>=.001&&lamp.half_extent<=1000.)||
       !(lamp.bias>=0.&&lamp.reach>lamp.bias*4.&&lamp.reach<=1000.)||
       lamp.resolution<16||lamp.resolution>2048||
       !(mask.threshold>=0.&&mask.threshold<=1.)||mask.width>16384||mask.height>16384||
       (mask.rgba.empty()&&(mask.width||mask.height))||
       mask.rgba.size()!=std::size_t(mask.width)*mask.height*4)
        throw std::invalid_argument("invalid visibility projection");
    const auto light=unit(lamp.direction);
    if(!light)throw std::invalid_argument("missing source direction");
    const auto axis=std::abs(light->y)<.97?Vec3{0,1,0}:Vec3{0,0,1};
    const auto right=*unit(cross(*light,axis)),up=cross(right,*light);
    const int size=int(lamp.resolution);
    const double scale=size/(2.*lamp.half_extent),offset=.5*(size-1);
    std::vector<Vec3> projected;
    projected.reserve(vertices.size());
    for(auto& v:vertices){
        if(!bounded(v.position)||!(std::abs(v.u)<=1.e6&&std::abs(v.v)<=1.e6))
            throw std::invalid_argument("invalid visibility vertex");
        auto p=v.position-lamp.centre;
        projected.push_back({dot(p,right)*scale+offset,dot(p,up)*scale+offset,dot(p,*light)});
    }
    std::vector<float> depth(size*size,-std::numeric_limits<float>::infinity());
    for(std::size_t j=0;j<casters.size();j+=3){
        auto ia=casters[j],ib=casters[j+1],ic=casters[j+2];
        if(std::max({ia,ib,ic})>=vertices.size())throw std::invalid_argument("invalid caster index");
        auto a=projected[ia],b=projected[ib],c=projected[ic];
        auto ab=b-a,ac=c-a;
        const double det=ab.x*ac.y-ab.y*ac.x;
        if(std::abs(det)<1.e-8)continue;
        auto lo=[size](double p){return int(std::clamp(std::ceil(p),0.,double(size)));};
        auto hi=[size](double p){return int(std::clamp(std::floor(p),-1.,double(size-1)));};
        const int x0=lo(std::min({a.x,b.x,c.x})),x1=hi(std::max({a.x,b.x,c.x}));
        const int y0=lo(std::min({a.y,b.y,c.y})),y1=hi(std::max({a.y,b.y,c.y}));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x){
            double wb=((x-a.x)*ac.y-(y-a.y)*ac.x)/det;
            double wc=(ab.x*(y-a.y)-ab.y*(x-a.x))/det,wa=1.-wb-wc;
            if(std::min({wa,wb,wc})< -1.e-9)continue;
            const float z=float(a.z+ab.z*wb+ac.z*wc);
            auto& previous=depth[y*size+x];
            if(z<=previous||std::abs(z)>lamp.half_extent)continue;
            const auto& va=vertices[ia];const auto& vb=vertices[ib];const auto& vc=vertices[ic];
            if(opaque(mask,wa*va.u+wb*vb.u+wc*vc.u,wa*va.v+wb*vb.v+wc*vc.v))previous=z;
        }
    }
    std::vector<float> result(vertices.size());
    // A tent filter in light space. Compare each tap before averaging to keep
    // a transparent border from bleeding foreground depth into an open ray.
    for(std::size_t i=0;i<projected.size();++i){
        auto p=projected[i];
        if(p.x<0||p.y<0||p.x>size-1||p.y>size-1||std::abs(p.z)>lamp.half_extent)continue;
        const int cx=int(p.x),cy=int(p.y);
        double blocked=0.;
        for(int y=std::max(cy-2,0);y<=std::min(size-1,cy+3);++y)
            for(int x=std::max(cx-2,0);x<=std::min(size-1,cx+3);++x){
                double dz=depth[y*size+x]-p.z;
                if(dz<=lamp.bias||dz>=lamp.reach)continue;
                const double tent=(3.-std::abs(x-p.x))*(3.-std::abs(y-p.y));
                blocked+=tent*ramp(lamp.bias,lamp.bias+std::min(.16*lamp.reach,2./scale),dz)*
                              (1.-ramp(.48*lamp.reach,lamp.reach,dz));
            }
        result[i]=float(std::clamp(blocked/81.,0.,1.));
    }
    return result;
}
}
