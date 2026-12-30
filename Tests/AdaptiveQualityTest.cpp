#include "Core/AdaptiveQuality.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>

using Q=ge::AdaptiveQuality;
void require(bool ok,const char* s){if(!ok)throw std::runtime_error(s);}
template<class F>void reject(F f){
    try{f();}catch(const std::invalid_argument&){return;}
    throw std::runtime_error("accepted invalid quality parameters");
}
int main()try{
    Q a,b;
    Q::Limits p{0,3,10.,2,24,3};
    a.reset(p,3);b.reset(p,3);
    auto step=[&](double cost){
        a.observe(.5*cost,1);a.observe(.5*cost,1);
        b.observe(cost,2);
        require(a.level()==b.level()&&a.costMs()==b.costMs()&&a.windows()==b.windows()&&
                a.changes()==b.changes(),"tick partition changed decision");
    };
    auto window=[&](double cost){for(unsigned i=0;i<12;++i)step(cost);};
    step(900.);require(!a.windows(),"counted setup");
    window(11.);require(a.level()==3,"single marginal window");
    window(10.);window(11.);require(a.level()==3,"non-consecutive overload");
    window(11.);require(a.level()==2,"late demotion");
    step(300.);window(22.);require(a.level()==1,"severe overload");
    step(300.);window(6.);
    for(int i=0;i<80;++i)window(6.);
    require(a.level()==1&&a.changes()==2,"flapping at reduced load");
    window(2.);window(2.);require(a.level()==1,"promoted too early");
    window(2.);require(a.level()==2,"did not recover after pressure released");
    step(400.);window(1.);window(1.);window(1.);require(a.level()==3,"did not reach full quality");
    for(unsigned lo=0;lo<4;++lo)for(unsigned hi=lo;hi<4;++hi){
        p.minimum=lo;p.maximum=hi;a.reset(p,3);
        for(int i=0;i<500;++i)require(a.observe(50.,2)>=lo,"violated lower bound");
        require(a.level()==lo,"lower limit");
        a.reset(p,0);
        for(int i=0;i<500;++i)require(a.observe(.5,2)<=hi,"violated upper bound");
        require(a.level()==hi,"upper limit");
    }
    p={};a.reset(p,1);
    for(double bad:{-1.,std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()}){
        reject([&]{a.observe(bad,2);});reject([&]{Q::Limits t;t.budgetMs=bad;a.reset(t,2);});
    }
    reject([&]{a.observe(1.,0);});reject([&]{a.observe(1.,25);});
    reject([&]{a.reset({2,1},2);});reject([&]{a.reset({0,4},0);});
    reject([&]{a.reset({},4);});reject([&]{a.reset({0,3,10.,4,3},1);});
    require(!a.windows()&&!a.changes()&&a.level()==1,"invalid input mutated policy");
    std::cout<<"PASS partition, ten quality ranges, overload, hysteresis, recovery and bad samples\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
