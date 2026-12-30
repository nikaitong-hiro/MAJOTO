#pragma once
#include "Physics/FlowBox.hpp"
#include <algorithm>
#include <stdexcept>

namespace ge::physics {
// Re-sample the reference obstacle, never the previous raster. Ground is
// fixed at y=0. A half-open cell contains its lower faces. The operation
// does not change any flow state or apply an impulse.
struct FlowPose {
    using V=FlowBox::V;
    V x{1,0,0},y{0,1,0},z{0,0,1},offset{};
    V rotate(V v)const{return x*v.x+y*v.y+z*v.z;}
    V apply(V v)const{return rotate(v)+offset;}
    V inverse(V v)const{
        v=v-offset;
        return {math::dot(v,x),math::dot(v,y),math::dot(v,z)};
    }
    void raster(const FlowBox& box,std::span<const unsigned char> source,
                std::vector<unsigned char>& dest)const{
        const int nx=box.count(0),ny=box.count(1),nz=box.count(2);
        auto unit=[](V v){return std::abs(math::dot(v,v)-1.)<1.e-9;};
        if(!(source.size()==size_t(nx*ny*nz)&&source.data()!=dest.data()&&
             unit(x)&&unit(y)&&unit(z)&&std::abs(math::dot(x,y))<1.e-9&&
             math::length(math::cross(x,y)-z)<1.e-9&&math::dot(offset,offset)<1.e12))
            throw std::invalid_argument("flow raster transform");
        const double h=box.spacing();
        dest.resize(source.size());
        box.layers([&](int first,int stop)noexcept{
            for(int k=first;k<stop;k++)for(int j=0;j<ny;j++)for(int i=0;i<nx;i++){
                const auto p=inverse(box.point(i,j,k))*(1./h);
                const double a=p.x+.5*nx,b=p.y,c=p.z+.5*nz;
                dest[(k*ny+j)*nx+i]=a>=0&&a<nx&&b>=0&&b<ny&&c>=0&&c<nz?
                    source[(int(c)*ny+int(b))*nx+int(a)]:0;
            }
        });
    }
};
}
