#include "Physics/SoilBed.hpp"
#include <iostream>
#include <cmath>
#include <limits>
using S=ge::physics::SoilBed;
void check(bool v,const char* msg){if(!v)throw std::runtime_error(msg);}
int main()try{
    S a;
    constexpr S::Soil mud{.16,8000.,.17,.36},firm{};
    auto pass=[&](S& bed,S::Soil medium,double load,int slices,double x){
        for(int n=0;n<slices;n++){
            const double dz=6./slices;
            bed.press(medium,{x,-8.+3.-(n+.5)*dz,1.,0.,load,dz,.25*dz});
        }
    };
    pass(a,firm,40000.,240,0.);pass(a,mud,0.,240,0.);pass(a,mud,155.,240,0.);
    a.press(mud,{0.,0.,1.,0.,40000.,0.,0.});
    check(a.blocks().empty(),"unloaded, static, below yield or rigid surface changed");
    pass(a,mud,35500.,240,0.);
    const auto first=-a.height(0.,-8.);
    check(first>.009&&first<.04&&a.height(.5,-8.)>0.,"rut/bank");
    std::cout<<"symmetric banks "<<a.height(-.5,-8.)<<" / "<<a.height(.5,-8.)<<" m\n";
    check(std::abs(a.height(-.5,-8.)-a.height(.5,-8.))<1.e-7,"edge symmetry");
    check(a.height(2.,-8.)==0.&&a.height(0.,-15.)==0.,"locality");
    check(std::abs(a.height(-1.e-8,-8.)-a.height(1.e-8,-8.))<1.e-8,"negative boundary");
    auto clone=a;
    pass(a,mud,35500.,240,0.);
    auto second=-a.height(0.,-8.);
    check(first==-clone.height(0.,-8.)&&second>first&&second-first<first,"copy or hardening");
    S fine;pass(fine,mud,35500.,480,0.);
    double error=std::abs(first+fine.height(0.,-8.));
    check(error<.00003,"spatial rate variation");
    S more;pass(more,mud,65000.,240,0.);
    check(-more.height(0.,-8.)>first,"load response");
    for(int i=0;i<60;i++)pass(a,mud,50000.,60,i%3==0?.46:0.);
    check(a.height(0.,-8.)>=-mud.limit-1.e-6&&a.height(.875,-8.)<=.096,"bounded");
    const auto& v=a.volume();
    check(v.compacted>0&&v.deposited>0&&std::abs(v.excavated-v.deposited-v.compacted)<1.e-10,"ledger");
    check(std::abs(a.netVolume()+v.compacted)<1.e-9,"spatial volume");
    bool bad=false;
    try{a.press(mud,{0.,0.,1.,0.,-3.,0.,0.});}catch(const std::invalid_argument&){bad=true;}
    check(bad,"negative patch");
    std::cout<<"rut m 1/2 "<<first<<" "<<second<<" resolution delta "<<error
             <<" volume residual "<<a.netVolume()+v.compacted<<" m3\n";
    std::cout<<"PASS locality, copy isolation, pressure, saturation, no creep and bank accounting\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
