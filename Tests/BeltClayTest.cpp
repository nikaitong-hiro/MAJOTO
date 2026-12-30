#include "Physics/BeltClay.hpp"
#include "Physics/SoilBed.hpp"
#include <iostream>
#include <stdexcept>
using C=ge::physics::BeltClay;
static void check(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
int main()try{
    constexpr C::Node path[]={{0.,0.},{4.,0.},{4.,1.},{0.,1.}};
    C::Route loop(path);
    for(double d:{-50.,-1.2,0.,9.995,42.3})for(unsigned i=0;i<C::count;i++)
        check(C::nearest(loop,d,C::station(loop,d,i))==i,"inverse");
    check(std::abs(loop.at(-.1).point.y-.1)<1.e-8,"reverse");
    C a;ge::physics::SoilBed b;
    auto q=a.ask(loop,0,0.,0.,35000.,.16,.6);
    check(q.request>0.&&a.ask(loop,1,0.,0.,0.,.1,.6).request==0.,"contact load");
    b.press({.15,6500.,.15,.3},{0.,0.,1.,0.,35000.,.36,0.},q.request);
    a.receive(0,q,b.volume().lifted,.6);
    const double start=a.attached(0);
    check(start>0.&&start<=q.request&&a.attached(1)==0.,"pickup");
    constexpr double dt=1./120.;
    auto pose=[](auto,unsigned,double){return C::Launch{{0.,.72,0.},{.6,1.,1.2}};};
    auto dry=[](auto){return 0.;};
    for(int i=0;i<600;i++)a.turn(loop,0,0.,0.,dt,pose,dry);
    check(a.attached(0)==start&&a.wetness(0)<.6,"idle drying");
    auto clone=a;
    for(int i=0;i<120;i++)clone.turn(loop,0,0.,0.,dt,pose,[](auto){return 1.;});
    check(clone.wetness(0)>.95&&a.wetness(0)<.6,"independent wetting");
    std::array<C::Node,96> arc{};
    for(size_t i=0;i<arc.size();i++){
        double t=6.283185307179586*double(i)/arc.size();
        arc[i]={.5*std::sin(t),.5-.5*std::cos(t)};
    }
    C::Route curve(arc);
    for(int k=0;k<150;k++)a.turn(curve,0,k*dt,1.,dt,pose,dry);
    check(a.attached(0)==start,"slow turn should retain coating");
    for(int k=0;k<32&&a.airborne()==0.;k++)a.turn(curve,0,1.25+k*10.*dt,10.,dt,pose,dry);
    check(a.airborne()>0.&&a.attached(0)<start,"release");
    for(int i=0;i<140;i++)a.fly(dt,{2.,0.,0.},[&](double x,double z){return b.height(x,z);},
        [&](double x,double z,double v){return b.settle(x,z,v);});
    const auto& sum=b.volume();
    check(a.airborne()==0.&&sum.returned>0.&&a.flecks().size()==1,"landing");
    check(std::abs(a.error())<1.e-12&&std::abs(b.netVolume()+sum.compacted+sum.lifted-sum.returned)<1.e-9,"balance");
    for(int k=0;k<48&&clone.airborne()==0.;k++)clone.turn(curve,0,-k*10.*dt,-10.,dt,pose,dry);
    bool guard=false;
    for(int i=0;i<120;i++)clone.fly(dt,{},[](double,double){return 0.;},[](double,double,double){return 0.;},
        [&](auto from,C::Particle& p){if(from.y<.75&&p.pos.y>=.75){guard=true;p.velocity.y=-.5;}});
    check(guard,"impact with guard");
    check(clone.ledger().residue>0.&&std::abs(clone.error())<1.e-12,"locked");
    bool rejects=false;
    try{a.receive(0,q,.5,.5);}catch(const std::invalid_argument&){rejects=true;}
    check(rejects,"overflow");
    std::cout<<"PASS reverse, isolation, stationary drying, saturation, detachment, impact and lock\n"
        <<"lifted "<<sum.lifted<<" returned "<<sum.returned<<" m3 balance "<<a.error()<<'\n';
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
