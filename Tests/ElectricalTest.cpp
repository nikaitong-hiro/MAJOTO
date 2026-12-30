#include "Physics/Alternating.hpp"
#include "Physics/Radio.hpp"
#include <cmath>
#include <numbers>
#include <iostream>
#include <stdexcept>
using namespace ge::physics;
static void check(bool b){if(!b)throw std::runtime_error("AC or RF invariant");}
int main()try{
    constexpr double w=2.*std::numbers::pi*400.;
    auto a=ac::solve({100.,400.,3.,4./w,0.,0.,3});
    check(std::abs(a.amps-20.)<1.e-10&&std::abs(a.powerFactor-.6)<1.e-10&&
          std::abs(a.lineV-100.*std::sqrt(3.))<1.e-10&&a.reactiveVar>0.);
    auto b=ac::solve({100.,400.,3.,0.,1./(w*4.),1.,1});
    check(b.reactiveVar<0.&&std::abs(b.lineLossW-b.amps*b.amps)<1.e-10);
    auto c=ac::solve({120.,400.,8.,4./w,1./(w*4.),0.,1});
    check(std::abs(c.realW-1800.)<1.e-8&&std::abs(c.reactiveVar)<1.e-9);
    const auto rf=radio::tune(9.4e9,.5);
    auto q=radio::propagate(rf,rf.wavelengthM/8.,2.);
    check(std::abs(q.inPhase)<1.e-12&&std::abs(q.quadrature+1.)<1.e-12);
    check(radio::propagate(radio::tune(9.4e9,0.),4000.,1.).magnitude()==0.);
    try{ac::solve({100.,0.,3.});return 2;}catch(const std::invalid_argument&){}
    try{radio::tune(0.,1.);return 3;}catch(const std::invalid_argument&){}
    std::cout<<"PASS RLC, power factor, Y line voltage, phase, RF envelope, carrier off\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
