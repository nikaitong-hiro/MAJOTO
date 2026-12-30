#include "Renderer/Fibre.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <source_location>

using namespace ge;
static void check(bool ok,std::source_location s=std::source_location::current()){
    if(!ok)throw std::runtime_error("fibre test line "+std::to_string(s.line()));
}
int main()try{
    // A longitudinal V chart and a rotated, mirrored U chart. The second
    // vertex is also used by a non-hair draw. The third chart has zero UV area.
    render::CoverVertex v[]={{{0,0,0},0,0},{{1,0,0},1,0},{{1,2,0},1,1},{{0,2,0},0,1},
       {{2,0,0},1,0},{{3,0,0},1,1},{{3,2,0},0,1},{{2,2,0},0,0},
       {{4,0,0}},{{4,1,0}},{{5,1,0}}};
    const unsigned tris[]={0,1,2,0,2,3,4,5,6,7,6,4,8,9,10,0,0,1};
    const unsigned protect[]={1};
    const auto map=render::fibre_map(v,tris,{0,1,0},protect);
    check(map.rows.size()==7);
    for(auto row:map.rows){
        check(row.centre!=1 && row.centre<8 && row.alongU==(row.centre>=4));
        for(double a:{-.75,0.,.82,2.45}){
            auto t=map.evaluate(row,[&](unsigned i){
                auto p=v[i].position;
                return math::Vec3{p.x+6000000.,std::cos(a)*p.y-10000.,std::sin(a)*p.y+240.};
            });
            check(math::length(t-math::Vec3{0.,std::cos(a),std::sin(a)})<1.e-6);
        }
        auto bent=map.evaluate(row,[&](unsigned i){
            auto p=v[i].position;
            return math::Vec3{p.x,p.y,(i<4?.5:-.5)*p.y};
        });
        check(std::abs(bent.z-(row.centre<4?.5:-.5))<1.e-6);
    }
    double error=0.;
    for(int i=-60;i<=60;++i)for(int j=0;j<360;++j){
        auto t=*math::unit({std::cos(.018*i)*std::sin(.021*j),std::sin(.018*i),std::cos(.018*i)*std::cos(.021*j)});
        auto packed=render::pack_fibre(t);auto b=unsigned(packed);
        auto read=[&](int n){return (int((b>>n)&255)-128)/127.;};
        auto decoded=*math::unit({read(0),read(8),read(16)});
        auto delta=math::length(decoded-t);
        check(float(b)==packed&&delta<.007);
        if(delta>error)error=delta;
    }
    check(render::pack_fibre({})==0 && render::pack_fibre({NAN,1,0})==0);
    unsigned invalid[]={0,1,11};bool rejected=false;
    try{(void)render::fibre_map(v,invalid,{0,1,0});}catch(const std::out_of_range&){rejected=true;}
    check(rejected);v[0].u=NAN;rejected=false;
    try{(void)render::fibre_map(v,tris,{0,1,0});}catch(const std::invalid_argument&){rejected=true;}
    check(rejected);
    std::cout<<"PASS mirrored, rotated charts / exclusions / singular / bend and rigid / 43560 directions, max unit error="<<error<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
