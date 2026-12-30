#include "Physics/FlightWeather.hpp"
#include "Physics/FixedWing.hpp"
#include "Core/FrameBudget.hpp"
#include <array>
#include <iostream>
#include <limits>

using namespace ge::physics;
void check(bool value){if(!value)throw std::runtime_error("weather or budget invariant");}
int main()try{
    constexpr FlightWeather layer{{3,0,1},{9,0,-7},{4,0,3},100};
    check(layer.sample(-3.,0)==layer.surface && layer.sample(100.,0)==layer.aloft);
    check(layer.sample(50.,0)==ge::math::Vec3{6.,0.,-3.});
    double error=0.,change=0.;
    for(int type:{0,1}){
        FixedWing f;
        f.reset(type,{0.,1000.,0.},359.,135.);
        for(unsigned tick=0;tick<layer.cycle;++tick){
            const auto flow=layer.sample(49.,tick);
            check(flow==layer.sample(49.,tick+layer.cycle));
            const auto v=f.velocity(),p=f.position;
            const double yaw=f.heading;
            f.update_wind(flow.x,-flow.z);
            error=std::max(error,ge::math::length(v-f.velocity()));
            change=std::max(change,std::abs(f.true_speed()-135.));
            check(f.position==p&&f.heading==yaw);
            const auto snapshot=f.encode();
            f.update_wind(flow.x,-flow.z);
            check(f.encode()==snapshot);
        }
        check(error<1.e-10 && change>1.);
        auto original=f.encode();
        try{f.update_wind(31.,0.);return 1;}catch(const std::invalid_argument&){}
        check(f.encode()==original);
        f.reset(type,{},0.);
        f.update_wind(7.,3.);
        check(f.ground_speed()==0.);
        f.reset(type,{0.,150.,0.},0.,1.);
        f.update_wind(0.,8.);
        FixedWing copy;copy.decode(f.encode());
        check(ge::math::length(copy.velocity()-ge::math::Vec3{0,0,-1})<1.e-10);
        f.reset(type,{0.,150.,0.},0.,360.);
        f.set_wind(0.,30.);
        f.update_wind(0.,-30.);
        copy.decode(f.encode());
        check(copy.true_speed()==420.);
        f.impact();f.update_wind(0.,0.);
        check(f.velocity()==ge::math::Vec3{} && f.failed);
    }
    const auto budget=ge::FrameBudget::measure(std::array{17.,18.,1000./60.,40.,8.,1000./30.,25.});
    check(budget.over60==5 && budget.over30==1 && budget.longestMs==1000./30.+25.);
    try{(void)layer.sample(std::numeric_limits<double>::infinity(),1);return 1;}catch(const std::invalid_argument&){}
    std::cout<<"PASS 28800 wind changes, max instantaneous ground velocity error="<<error
             <<" m/s, airspeed swing from initial="<<change<<" m/s, clock wrap, extremes, frame budgets\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
