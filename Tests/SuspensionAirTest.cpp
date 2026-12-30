#include "Physics/LinkResistance.hpp"
#include "Physics/TrackedSuspension.hpp"
#include "Physics/WindPower.hpp"
#include <iostream>
#include <limits>
using namespace ge::physics;
using V=ge::math::Vec3;
using R=LinkResistance<4>;
using S=TrackedSuspension<2>;
void check(bool ok){if(!ok)throw std::runtime_error("wheel load");}
void near(double a,double b){check(std::abs(a-b)<1.e-9);}
template<class F>void rejects(F f){try{f();}catch(const std::invalid_argument&){return;}check(false);}
int main(){
    constexpr S::Profile p{{-1.,1.},{1.e3,1.e3},1.,2.e3,1.,2.e3,2.e3,6.e4,.15,.18};
    // Stationary wheel with a vertical force below the hull. The global
    // force and moment cancel exactly against the lost ground reaction.
    for(double q:{-60.,60.})for(int j=0;j<4;++j){
        S s;S::External ext{};
        ext.lift=q;ext.nose=-p.z[j%2]*q;ext.bank=-(j<2?-1.:1.)*q;ext.joint[j]=q;
        for(int i=0;i<120;++i)s.advance(p,1./120.,{},0.,0.,0.,0.,ext);
        near(s.heave,0.);near(s.roll,0.);near(s.pitch,0.);
        for(int i=0;i<4;++i){
            near(s.loadDelta[i],i==j?-q:0.);
            near(s.load[i],p.mass*9.81/4.-(i==j?q:0.));
        }
        S control;ext.joint={};
        control.advance(p,1./120.,{},0.,0.,0.,0.,ext);
        check(control.heave*q>0.);
    }
    near(S::support(p,-.16,100.,-5.).normal,0.);
    near(S::support(p,.19,100.,65.).change,0.);
    near(S::support(p,.12,10.,100.).normal,0.);
    near(S::support(p,.12,10.,100.).change,-10.);
    near(S::support(p,0.,-10.,-15.).change,5.);
    // One deforming span transfers work to two distinct coordinates.
    R f;const V n{0.,10.,0.},t{0.,0.,4.};
    f.contribute(0,{0.,.75,.25},n,t);f.contribute(1,{0.,.25,-.5},n,t);
    near(f.total()[0],8.5);near(f.total()[1],.5);
    near(R::work(f.total(),{1.,-2.,0.,0.}),7.5);
    R::Row filtered{};f.filter(filtered,.5,.25);
    near(filtered[0],8.5/8.);near(filtered[1],.5/8.);
    rejects([&]{f.contribute(4,{},n,t);});rejects([&]{f.filter(filtered,1.1,.5);});
    rejects([&]{f.contribute(0,{0.,std::numeric_limits<double>::infinity(),0.},n,t);});
    WindPower meter;
    for(int i=0;i<240;i++)meter.push(WindPower::mechanical({}, {},0.,{}, {},{},i<120?4.:-1.5));
    auto m=meter.read();near(m.last.totalW(),-1.5);near(m.jointJ,-1.5);
    near(m.rigidJ+m.beltJ,0.);
    std::cout<<"PASS support reaction, no double load, lift-off, stops, span work, rolling work\n";
}
