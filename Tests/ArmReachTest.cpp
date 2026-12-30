#include "Animation/ArmReach.hpp"
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace ge::math;
using ge::animation::reach_arm;
void check(bool ok){if(!ok)throw std::runtime_error("reach check failed");}
int main(){
    const Vec3 s{.1,1.38,.07},e=s+Vec3{.25,0,0};
    double worst=0;
    int count=0;
    for(double b:{.18,.25,.31})for(int i=0;i<=120;++i)for(double side:{-1.,1.}){
        const double r=i*.006;
        const Vec3 t=s+Vec3{side*.6*r,0.,-.8*r};
        auto result=reach_arm(s,e,t,{0,-1,0},.25,b);
        check(result.has_value());
        auto [joint,end,limited]=*result;
        const auto error=std::max(std::abs(length(joint-s)-.25),std::abs(length(joint-end)-b));
        check(error<1.e-8&&joint.y<=s.y);
        if(r>std::abs(.25-b)+1.e-6&&r<.25+b-1.e-6)check(!limited&&length(end-t)<1.e-9);
        if(r>.25+b+1.e-6)check(limited);
        worst=std::max(worst,error);++count;
    }
    for(double k:{0.,1.e-8,-1.e-8}){
        auto a=reach_arm(s,e,s+Vec3{0,0,-.33},{k,0,-1},.25,.25);
        check(a&&a->elbow.x>s.x);
    }
    check(!reach_arm(s,e,s,{},0,.2)&&!reach_arm(s,e,s,{},.2,-1));
    check(!reach_arm(s,e,s,{0,std::numeric_limits<double>::quiet_NaN(),0},.2,.3));
    std::cout<<"PASS reach poses="<<count<<" maxLengthError="<<worst<<" m, pole fallback and invalid input checked\n";
}
