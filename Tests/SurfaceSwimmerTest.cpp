#include "World/SurfaceSwimmer.hpp"
#include <iostream>
using ge::world::SurfaceSwimmer;
constexpr ge::world::SwimProfile p{.43,1.078,.65,2.19,3.82,12.,9.81,3.77,12.,13.31,3.43,5.26};
void check(bool pass){if(!pass)throw std::runtime_error("Swimmer check failed");}
int main(){
    SurfaceSwimmer body(p);
    check(!body.immersed(.43)&&body.immersed(.431));
    auto bad=p;bad.damping=0.;
    try{SurfaceSwimmer invalid(bad);return 2;}catch(const std::invalid_argument&){}
    try{body.step(.2,1.,false,{},false,true);return 3;}catch(const std::invalid_argument&){}
    for(int hz:{60,120,144,240})for(double initial:{.01,.49,2.}){
        body.reset();double depth=initial;
        for(int i=0;i<hz*3;++i)depth-=body.step(1./hz,depth,false,{1.,0.,1.},false,false).y;
        auto v=body.velocity();
        check(std::abs(depth-(p.floatDepth+p.gravity/p.damping/p.response))<1.e-6);
        check(std::abs(v.y)<1.e-5&&std::abs(std::hypot(v.x,v.z)-p.pace)<1.e-6);
        check(body.step(0.,depth,false,{},true,true)==ge::math::Vec3{}&&body.velocity()==v);
        check(body.step(1./hz,depth,false,{},false,true).y>0.&&body.velocity().y==p.kickSpeed);
        body.reset();check(body.step(1./hz,.8,true,{},false,true).y==0.);
        check(body.step(1./hz,.61,false,{},false,true).y<0.);
        body.reset();
        for(int i=0;i<hz;++i)body.step(1./hz,depth,false,{0.,0.,-1.},true,false);
        check(std::abs(body.velocity().z+p.sprint)<1.e-6);
    }
    std::cout<<"PASS equilibrium, kick eligibility, acceleration, diagonal and boost at four rates\n";
}
