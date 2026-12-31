#include "Physics/WaterJet.hpp"
#include "Physics/SurfaceSound.hpp"
#include <vector>
#include <iostream>
#include <cstdlib>
#include <limits>
#include <source_location>
using namespace ge::physics::water;
void check(bool ok,std::source_location line=std::source_location::current()){
    if(!ok){std::cerr<<"jet test failure at "<<line.line()<<"\n";std::exit(1);}
}
template<class F> void reject(F f){
    try{f();}catch(const std::invalid_argument&){return;}
    check(false);
}
int main(){
    constexpr JetProfile p{1.86,2.,1.831,1.831*1.96};
    WaterJet a(p),b(p);
    check(!a.active()&&std::abs(a.fall(a.flight())-p.drop)<1.e-12);
    check(a.fall(-1.)==0.&&a.discharge(1.)==0.);
    a.set(true);a.advance(.25);
    check(a.state().flow>.4&&a.state().impact==0.&&a.state().wet==0.);
    a.advance(.75);b.set(true);
    for(int i=0;i<60;++i)b.advance(1./60.);
    check(a.state()==b.state()&&b.state().impact>.7&&b.state().wet>0.);
    a.set(false);a.advance(.30);
    check(a.state().flow==0.&&a.state().impact>.9&&a.discharge(.4)>.9);
    b.restore(a.state());
    for(int i=0;i<60;++i)a.advance(.0125);
    b.advance(.75);
    check(a.state()==b.state()&&a.state().impact==0.&&a.state().wet>0.);
    for(int i=0;i<10;++i)b.advance(1.);
    check(!b.active());
    b.set(true);b.advance(.1);b.set(false);b.advance(.13);b.set(true);b.advance(.05);
    check(b.discharge(.04)>0.&&b.discharge(.09)==0.&&b.discharge(.20)>0.);
    const auto before=b.state();
    auto bad=before;bad.packets.back()=std::numeric_limits<double>::quiet_NaN();
    reject([&]{b.restore(bad);});check(before==b.state());
    reject([&]{a.advance(-.1);});reject([&]{a.advance(2.);});
    reject([]{WaterJet jet({100.,2.,3.,4.});});
    reject([]{WaterJet jet({.1,0.,3.,4.});});
    ge::audio::SurfaceListening scene;
    scene.water=scene.motor={0,0,3000};scene.muted=false;
    auto noise=[&](double x,double amount){
        ge::audio::SurfaceMixer mixer;
        std::vector<std::int16_t> pcm(16000);
        auto env=scene;
        env.outlets[0]={{x,0,0},amount,amount,.8,true};
        mixer.render(env,pcm);
        return pcm;
    };
    const auto east=noise(1.5,1.),west=noise(-1.5,1.),far=noise(12.,1.),quiet=noise(1.5,0.);
    long long left=0,right=0,distant=0;
    for(size_t i=0;i<east.size();i+=2){
        check(east[i]==west[i+1]&&east[i+1]==west[i]);
        left+=std::abs(east[i]-quiet[i]);right+=std::abs(east[i+1]-quiet[i+1]);
        distant+=std::abs(far[i+1]-quiet[i+1]);
    }
    std::cout<<"Relative contributions "<<left<<" / "<<right<<" / "<<distant<<std::endl;
    check(right>left*4&&right>distant*10&&left>0);
    reject([&]{noise(1.,1.1);});
    std::cout<<"Stereo location, attenuation and out-of-range rejection passed\n";
    std::cout<<"Gravity, delayed impact, valve pulses, dry-down and replay passed\n";
}
