#include "Physics/WetPatch.hpp"
#include <iostream>
#include <stdexcept>
using Patch=ge::physics::water::WetPatch;
static void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main()try{
    constexpr double dt=1./120.;
    Patch p(32,48,-2.,-3.,.03);
    check(!p.contains(-2.063,0.)&&p.depth(8.,-3.)==0.,"boundary");
    Patch::Contact shoe{{0,0,0},{1,0,0},{0,0,0},1,34000.,0.};
    for(int n=0;n<120;n++){p.interact(shoe,dt);p.advance(dt,0.,false);}
    check(p.parcels().empty()&&p.depth(0,0)==.03&&std::abs(p.residual())<1.e-10,"lake at rest");
    auto v=p.stored();
    p.refresh([](double x,double){return std::abs(x)<.32?-.06:0.;});
    check(p.stored()==v,"moving floor creates water");
    for(int n=0;n<420;n++)p.advance(dt,0.,false);
    std::cout<<"rut "<<p.depth(0,0)<<" shoulder "<<p.depth(1,0)<<" m\n";
    check(p.depth(0,0)>p.depth(1,0)+.036,"rut must fill");
    auto clone=p;
    shoe.velocity={0,0,-9.};
    auto drag=p.interact(shoe,dt);
    check(drag.force.z>0.&&drag.power>0.&&p.airborne()>0.&&clone.airborne()==0.,"spray and drag");
    for(int n=0;n<300;n++){
        if(n<90)p.interact(shoe,dt);
        p.advance(dt,72.,false,{3,0,.4});
        check(std::abs(p.residual())<1.e-9,"water balance");
    }
    const auto b=p.ledger();
    check(p.airborne()==0.&&b.returned>0.&&std::abs(b.launched-b.outside-b.returned)<1.e-10,"parcel balance");
    const double r=.00002*2.5*32*48*Patch::area;
    check(std::abs(b.rain-r)<1.e-12,"rain dimension");
    std::cout<<"rain "<<b.rain<<" launched "<<b.launched<<" returned "<<b.returned<<" outside "<<b.outside<<" m3\n";
    for(int n=0;n<2600;n++)p.advance(dt,0.,true);
    check(p.stored()<1.e-7&&std::abs(p.residual())<1.e-9,"draining");
    check(p.interact(shoe,dt).power==0.&&p.airborne()==0.,"dry");
    bool rejected=false;
    try{p.advance(.1,0.,false);}catch(const std::invalid_argument&){rejected=true;}
    check(rejected,"unsafe step");
    std::cout<<"PASS rest, rut, rain, spray, loss, drainage, balance "<<p.residual()<<" m3\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
