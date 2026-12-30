#include "Physics/Shallow.hpp"
#include "Test.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace ge::physics::water;
TEST(water,closed_gate_one_sided_wall){
    auto momentum=[](double bed){
        Grid g(2,1,16);
        g.at(0,0)={1,1,0,0,0};g.at(1,0).bed=bed;Balance b;
        g.step(.001,{true,false,false,false,0},b);
        CHECK(b.gate==0 && g.at(1,0).h==0);
        return g.at(0,0).qx;
    };
    CHECK(momentum(0)==momentum(10));
}
TEST(water,failure_keeps_sediment_ledger){
    Grid g(1,2,1);Balance b;
    g.at(0,0)={0,0,0,.5,10};g.at(0,1)={1,20,0,0,0};
    auto before=g.cells();auto original=b;
    test::throws<std::runtime_error>([&]{g.step(.1,{true,false,false,true,0},b);});
    CHECK(g.cells()==before && b==original);
}
TEST(water,sediment_crosses_seam){
    Grid g(42,1,1);Balance b;
    for(int i=0;i<42;++i) g.at(i,0).h=1.;
    g.at(35,0).s=.3;g.at(35,0).qx=1.;
    auto before=g.measure();
    for(int n=0;n<40;++n) g.step(1./120,{true,true,false,false,1},b);
    auto after=g.measure();
    CHECK(b.seam_sediment>.05 && std::abs(after.soil[2]-before.soil[2]-b.seam_sediment)<1e-10);
    CHECK(std::abs(after.s-.3)<1.e-10 && b.settled==0);
}
TEST(water,balanced_lake){
    Grid g(20,16,.25);
    for(int j=0;j<g.nz();++j) for(int i=0;i<g.nx();++i){
        auto& a=g.at(i,j);a.bed=.03*i+.013*j;a.h=2-a.bed;
    }
    Balance b;
    for(int i=0;i<100;++i) g.step(1./120,{},b);
    double worst=0;
    for(auto c:g.cells()) worst=std::max({worst,std::abs(c.h+c.bed-2),std::abs(c.qx),std::abs(c.qz)});
    std::cout<<"Lake max error="<<worst<<"\n";CHECK(worst<1.e-9);
}
TEST(water,pool_60s){
    Grid g(16,12,.25);
    for(int j=0;j<g.nz();++j) for(int i=0;i<g.nx();++i)
        g.at(i,j).h=(i==6 && j==7)?1.8:1.;
    Balance b;double start=g.measure().total(),drift=0;
    for(int n=0;n<7200;++n){
        g.step(1./120,{},b);auto m=g.measure();
        CHECK(m.minimum>=0);
        drift=std::max(drift,std::abs(m.total()-start)/start);
    }
    std::cout<<"Pool 60 s max relative drift="<<drift<<"\n";CHECK(drift<1.e-9);
}
TEST(water,dam_analytic){
    double previous=1.;
    for(int n:{128,256}){
        Grid g(n,1,16./n);
        for(int i=0;i<n/2;++i) g.at(i,0).h=2;
        Balance b;int steps=n*2;
        for(int i=0;i<steps;++i) g.step(.5/steps,{},b);
        double error=0,c=std::sqrt(9.81*2);
        for(int i=0;i<n;++i){
            auto xi=(g.x(i)-8)/.5;
            double exact=xi< -c?2.:xi>2*c?0.:(2*c-xi)*(2*c-xi)/(9*9.81);
            error+=std::abs(exact-g.at(i,0).h)/n;
        }
        std::cout<<"Dam Riemann n="<<n<<" MAE="<<error<<" m\n";
        CHECK(error<=.12 && error<previous);previous=error;
    }
}
