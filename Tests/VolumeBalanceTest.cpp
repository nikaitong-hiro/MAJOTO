#include "Physics/VolumeBalance.hpp"
#include <iostream>
#include <stdexcept>
#include <limits>
namespace {
using B=ge::physics::VolumeBalance;
using W=B::W;
using S=B::S;
using V=B::V;
using Grid=S::VehicleGrid;
void check(bool value,const char* text){if(!value)throw std::runtime_error(text);}
template<class Fn>void rejects(Fn fn){
    try{fn();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("would accept invalid history");
}
bool near(double a,double b){return std::abs(a-b)<1.e-8;}
void clocks(){
    std::vector<S::Record> h;
    auto make=[&](auto f,int initial=500){
        h.clear();
        S::F::Loads q{};q.pressure.z=1000.;
        for(int i=0;i<=B::duration;i++){
            if(i){
                q.pressure=q.pressure+V{1.,2.,f(i-1)}*.001;
                q.viscous=q.viscous+V{0.,0.,.5}*.001;
                q.torque=q.torque+V{-2.,3.,-4.}*.001;
            }
            h.push_back({initial+i,q});
        }
    };
    W::Section sec{2,10.,2.,5.,.1,50.};
    auto read=[&](){return B::read(h,sec,{0.,0.,10.});};
    make([](int){return 99.5;});
    auto a=read();
    check(a.complete&&a.flushed&&a.quiet&&a.recent.quiet&&a.begin==500&&a.end==1460,"clock");
    check(near(a.mean.pressure.z,99.5)&&near(a.mean.viscous.z,.5)&&near(a.axial,100.)&&
        near(a.mean.force().x,1.)&&near(a.mean.force().y,2.)&&near(a.mean.torque.x,-2.)&&
        near(a.mean.torque.y,3.)&&near(a.mean.torque.z,-4.)&&near(a.rms,0.),"body means");
    check(!B::read(std::span(h).first(B::duration),sec,{0.,0.,10.}).complete,"incomplete");
    make([](int){return 99.5;},499);
    check(!read().flushed&&!read().quiet&&read().recent.quiet,"short not long");
    make([](int j){return 89.5+5.*(j/B::segment);});
    a=read();
    check(a.recent.quiet&&!a.quiet&&near(a.axial,100.)&&near(a.rms,std::sqrt(50.)*.01)&&
        near(a.blocks[0],90.)&&near(a.blocks[4],110.)&&near(a.spread,.2),"steady last block but drifting");
    check(B::read(h,sec,{0.,0.,10.},.21,.08).quiet,"relaxed thresholds");
    make([](int j){return j%2?109.5:89.5;});a=read();
    check(near(a.spread,0.)&&near(a.rms,.1)&&!a.quiet&&!a.recent.quiet,"alias");
    make([](int){return -100.5;});
    check(!read().quiet&&B::read(h,sec,{0.,0.,-10.}).quiet,"sign");
    make([](int){return -.5;});check(!read().quiet,"vanishing signal");
    h[18].ms++;rejects(read);h[18].ms--;
    h[45].impulse.torque.y=std::numeric_limits<double>::quiet_NaN();rejects(read);
    h[45].impulse.torque.y=0.;h[100].impulse.viscous.x=std::numeric_limits<double>::infinity();rejects(read);
    rejects([&]{B::read({},sec,{1.,0.,10.});});
    rejects([&]{B::read({},sec,{0.,0.,10.},1.5,.08);});
    sec.speed=std::numeric_limits<double>::infinity();rejects([&]{B::read({},sec,{0.,0.,sec.speed});});
    std::cout<<"PASS signed force, three moments, independent 192/960 ms windows, transit, drift, alias, invalid samples\n";
}
void grids(){
    S::Project model{L"test",S::Mask(S::nx*S::ny*S::nz),true,S::Mask(8*S::nx*S::ny*S::nz)};
    for(int z=16;z<20;z++)for(int y=0;y<4;y++)for(int x=22;x<30;x++)model.mask[S::index(x,y,z)]=1;
    model.detailed[(39*40+5)*112+43]=1;
    S study(model);
    auto a=W::section(study.flow());
    study.to(1);study.paused=true;study.restartVehicle(Grid::split,false);
    check(study.time()==0.&&!study.paused&&study.history().size()==1&&study.fine()&&!study.measured()&&
        study.vehicleGrid()==Grid::split&&W::section(study.flow()).area==a.area,"split grid");
    for(int z=0;z<S::nz*2;z++)for(int y=0;y<S::ny*2;y++)for(int x=0;x<S::nx*2;x++)
        check(study.flow().solid({x,y,z})==bool(model.mask[S::index(x/2,y/2,z/2)]),"altered boundary");
    study.restartVehicle(Grid::measured,true);
    check(study.flow().solid({55,5,51})&&study.expanded()&&study.measured(),"new hull");
    study.restartVehicle(Grid::measured,true,true);
    check(study.outer()&&study.flow().solid({67,5,61})&&study.flow().config().cells==std::array<int,3>{160,52,124},"outer registration");
    rejects([&]{study.restartVehicle(Grid::split,false,true);});
    check(study.outer()&&study.measured(),"outer rollback");
    study.restartVehicle(Grid::coarse,false);
    check(!study.fine()&&!study.measured()&&!study.expanded()&&study.side()&&W::section(study.flow()).area==a.area,"restored shape");
    model.detailed.clear();S sparse(model);sparse.to(1);rejects([&]{sparse.restartVehicle(Grid::measured,true);});
    check(!sparse.expanded()&&near(sparse.time(),.001),"atomic restart");
    S sphere;rejects([&]{sphere.restartVehicle(Grid::coarse,true);});
    std::cout<<"PASS exact nested walls, ground, registration, restart and rollback\n";
}
}
int main()try{clocks();grids();return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
