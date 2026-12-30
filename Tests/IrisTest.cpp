#include "Renderer/Iris.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ge;
void check(bool ok){if(!ok)throw std::runtime_error("iris test");}
int main()try{
    const math::Vec3 mesh[]={{-4,0,0},{-2,0,0},{-2,2,0},{-4,2,0},
        {2,0,0},{4,0,0},{4,2,0},{2,2,0},{2,3,0},{5,3,0},{5,7,0},
        {-3,1,0},{-2.95,1,0},{-2.95,1.05,0},{-.5,-1,0},{4,-1,0},{4,7,0}};
    const std::uint32_t tris[]={11,12,13,0,1,2,2,3,0,6,5,4,4,7,6,8,9,10,14,15,16};
    const std::uint32_t moves[]={0,1,3,4,5,6,7,11,12,13,14,15,16};
    const auto eyes=render::iris_map(mesh,tris,moves,0.);
    check(eyes.size()==8 && render::iris_map(mesh,tris,{},0.).empty());
    std::array<bool,8> found{};
    for(const auto& e:eyes){
        check(e.index<8&&!found[e.index]&&e.side==(e.index>=4));
        found[e.index]=true;
        check(e.x==(mesh[e.index].x-(e.side?3.:-3.)) && e.y==mesh[e.index].y-1.);
    }
    double worst=0.;
    for(unsigned a=0;a<64;++a)for(int step=0;step<=1024;++step){
        const float v=step/512.f-1.f;
        const render::IrisVertex vertex{0,0,v,-v};
        const auto k=unsigned(-vertex.pack(a/63.))-1;
        check(k>>18==a);
        worst=std::max(worst,std::abs((k&511u)*(2./511.)-1.-v));
        worst=std::max(worst,std::abs(((k>>9)&511u)*(2./511.)-1.+v));
    }
    check(worst<=1./511.+1.e-7);
    check((render::IrisVertex{0,0,1,1}.pack(1.)==-16777216.f));
    try{(void)render::iris_map(mesh,std::array<std::uint32_t,3>{0,1,17},moves,0.);return 1;}catch(const std::out_of_range&){}
    try{(void)render::iris_map(mesh,std::array<std::uint32_t,1>{1},moves,0.);return 1;}catch(const std::invalid_argument&){}
    try{(void)eyes.front().pack(std::numeric_limits<double>::quiet_NaN());return 1;}catch(const std::invalid_argument&){}
    std::cout<<"PASS iris topology, independent eyes, glint and brow rejection, 64 apertures x 1025, max error="<<worst<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
