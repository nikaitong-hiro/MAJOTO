#include "Physics/VolumeWake.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
namespace {
using S=ge::physics::VolumeStudy;
using F=S::F;
using W=ge::physics::VolumeWake;
void check(bool a,const char* why){if(!a)throw std::runtime_error(why);}
template<class Fn> void rejects(Fn fn){
    try{fn();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("missing input validation");
}
bool near(double a,double b){return std::abs(a-b)<1.e-9;}
S::Project vehicle(){
    S::Project p{L"synthetic",S::Mask(S::nx*S::ny*S::nz),false,S::Mask(8*S::nx*S::ny*S::nz)};
    for(int z=15;z<18;z++)for(int y=0;y<4;y++)for(int x=16;x<23;x++){
        p.mask[S::index(x,y,z)]=1;
        for(int v=0;v<8;v++)p.detailed[(((z*2+v/4)*S::ny*2+y*2+(v/2)%2)*S::nx*2+x*2+v%2)]=1;
    }
    // Non-nested cell on top of the block.
    p.detailed[(30*40+8)*112+32]=1;
    return p;
}
void sections(){
    S experiment(vehicle());
    const auto& f=experiment.flow();
    const auto pivot=f.config().pivot;
    auto ref=W::section(f);
    check(near(ref.area,12*S::dx*S::dx)&&near(ref.blockage,12./800.)&&
          near(ref.transitMs(),21000/ref.speed)&&near(ref.coefficient(ref.area*ref.dynamicPressure),1.),"reference area");
    experiment.to(1);experiment.expand(true);
    auto a=W::section(f);
    check(!experiment.fine()&&experiment.time()==0&&experiment.history().size()==1&&
        a.area==ref.area&&near(a.length,25.5)&&near(a.blockage,12./(52*24)),"expand");
    check(f.config().pivot==pivot+F::V{2.25,0.,2.25}&&f.config().cells==F::I{68,24,52},"world pivot");
    check(f.solid({22,0,21})&&!f.solid({21,0,21}),"ground datum");
    experiment.to(1);experiment.expand(true);
    check(near(experiment.time(),.001),"no-op reset");
    experiment.paused=true;check(experiment.transfer()&&experiment.fine(),"refine padded volume");
    check(W::section(f).area==a.area&&W::section(f).blockage==a.blockage,"refine area");
    check(experiment.transfer()&&!experiment.fine(),"restore padded volume");
    experiment.geometry(true);
    check(experiment.fine()&&experiment.measured()&&experiment.expanded(),"measured state");
    check(f.config().cells==F::I{136,48,104}&&near(W::section(f).area,ref.area+S::dx*S::dx*.25),"detail area");
    auto p=vehicle();int total=0;
    for(int z=0;z<104;z++)for(int y=0;y<48;y++)for(int x=0;x<136;x++){
        const bool match=z>=12&&z<92&&x>=12&&x<124&&y<40&&p.detailed[((z-12)*40+y)*112+x-12];
        check(f.solid({x,y,z})==match,"expanded hull registration");
        total+=int(match);
    }
    check(total==7*4*3*8+1,"solid count");
    experiment.changeAxis();
    const auto b=W::section(f);
    check(b.axis==2&&near(b.area,(28+.25)*S::dx*S::dx)&&near(b.length,19.5),"side area");
    experiment.wind=4;experiment.start(S::Scene::custom,true);
    rejects([&]{W::section(f);});
    experiment.wind=0;experiment.expand(false);
    check(experiment.measured()&&experiment.fine()&&W::section(f).area==b.area&&f.config().pivot==pivot,"unpad");
    experiment.expand(true);experiment.start(S::Scene::sphere,false);
    check(!experiment.expanded()&&!experiment.measured()&&!experiment.fine(),"return to default");
    rejects([&]{experiment.expand(true);});
    F empty({{4,4,4},1.,{1.,{2.,0.,0.},1.e5},F::Edge::ground});
    rejects([&]{W::section(empty);});
    std::cout<<"PASS area, blockage, padding, registration, ground and remeshing\n";
}
void windows(){
    W::Section section{0,10,2,1,.1,50};
    std::vector<S::Record> h;
    auto make=[&](auto force,int offset=100){
        h.clear();
        F::Loads t{};t.pressure.x=123.;
        for(int i=0;i<=192;i++){
            if(i)t.pressure.x+=force(i-1)*.001;
            h.push_back({offset+i,t});
        }
    };
    auto read=[&](){return W::recent(h,section,{10.,0.,0.},{});};
    make([](int){return 100.;},99);
    check(read().complete&&!read().flushed&&!read().quiet,"early history");
    make([](int){return 100.;});
    auto a=read();
    check(a.complete&&a.quiet&&a.flushed&&near(a.mean,100.)&&near(a.rms,0)&&near(a.spread,0),"constant");
    check(!W::recent(std::span(h).first(192),section,{10.,0.,0.},{}).complete,"short");
    make([](int i){return i%2?110.:90.;});
    check(near(read().rms,.1)&&near(read().spread,0)&&!read().quiet,"unresolved high frequency");
    make([](int i){return 98.+2.*(i/64);});
    check(near(read().mean,100)&&near(read().spread,.04)&&!read().quiet,"trend");
    check(W::recent(h,section,{10.,0.,0.},{64,.05,.05}).quiet,"user threshold");
    make([](int){return -100.;});
    check(!read().quiet&&W::recent(h,section,{-10.,0.,0.},{}).quiet,"signed force");
    make([](int){return 0.;});
    check(!read().quiet,"zero signal");
    h[4].ms++;rejects(read);h[4].ms--;
    h[99].impulse.pressure.x=std::numeric_limits<double>::quiet_NaN();rejects(read);
    rejects([&]{W::recent(h,section,{10.,0.,0.},{0,.05,.05});});
    rejects([&]{W::recent(h,section,{10.,1.,0.},{});});
    std::cout<<"PASS exact windows, coherent drift, high-frequency oscillation, sign, span, gaps and non-finite samples\n";
}
}
int main()try{sections();windows();return 0;}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
