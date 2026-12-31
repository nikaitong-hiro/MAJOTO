#include "Physics/FreeAssembly.hpp"
#include <cmath>
#include <stdexcept>
#include <iostream>
using Body=ge::physics::FreeAssembly;
using V=Body::V;
void check(bool ok){if(!ok)throw std::runtime_error("assembly regression");}
int main(){
    std::vector<V> points;
    for(double x:{-1.,1.})for(double y:{-.5,.5})for(double z:{-.75,.75})points.push_back({x,y,z});
    const ge::math::Bounds core{{-1,-.5,-.75},{1,.5,.75}};
    auto box=Body::fit(points,core,2.);
    check(box.support.size()==8);
    Body::Material air{};
    air.airDrag=air.angularDrag=0.;
    auto sample=[&](int rate){
        Body::Motion m;
        m.position={0,5,0};
        box.impulse(m,{2,8,0},{1,0,0});
        auto w=box.omega(m);
        check(w.z>0.);
        for(int i=0;i<rate;++i)check(!box.step(m,{},air,1./rate).contacts);
        check(std::abs(m.position.y-(9.-air.gravity*.5))<1.e-9);
        check(std::abs(m.position.x-1.)<1.e-9&&std::abs(m.angularMomentum.z-8.)<1.e-9);
        check(std::abs(dot(m.frame.x,m.frame.y))<1.e-10);
        check(std::abs(dot(cross(m.frame.x,m.frame.y),m.frame.z)-1.)<1.e-10);
        return m;
    };
    auto a=sample(120),b=sample(240);
    check(dot(a.frame.x,b.frame.x)>.999999);
    for(bool shelf:{false,true}){
        Body::Motion m;
        m.position={0,3,0};m.velocity={1,0,0};
        Body::Floor floor{};
        if(shelf)floor.deckHalf={5,1,5};
        double impact=0.;
        for(int i=0;i<1800&&!m.sleeping();++i){
            impact+=box.step(m,floor,{},1./120.).normalImpulse;
            for(V v:box.support)check(Body::clearance(m.position+m.frame.rotate(v),floor)>-1.e-8);
        }
        check(impact>0.&&m.sleeping()&&std::abs(m.position.y-(shelf?1.5:.5))<.002);
        box.impulse(m,{0,1,0},{});
        check(!m.sleeping());
    }
    points.push_back({0,0,-5});
    auto extended=Body::fit(points,core,2.);
    check(extended.support.size()>box.support.size());
    bool rejected=false;
    try{box.step(a,{},{},1.);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected);
    std::cout<<"PASS rigid motion, impulses, contacts, friction, deck, sleep, wake, timestep"<<std::endl;
}
