#pragma once
#include "Substance.hpp"
#include "World/Celestial.hpp"
#include <array>
#include <string>

namespace ge::physics::orbital {
// Local frame: X along track, Y radial, Z opposite the orbit normal.
// A sun-tracking generator, separate bladder walls and two closed volumes.
struct Passage {
    math::Vec3 position,velocity,sun;
    double phase,period,latitude,longitude,untilEdge;
    bool shadow;
};
struct Vessel {
    matter::Water water;
    double wallK{};
    bool demand{};
};
struct Counters {
    double generatedJ{},shuntedJ{},busJ{},wireJ{},pumpJ{},heaterJ{},radiantJ{},unservedJ{};
    std::int64_t movedMg{};
};
struct Power {
    double arrayW{},demandW{},pumpW{},heaterW{},lineW{},volts{};
    bool locked{},brownout{};
};
enum class Key {Pump,Reverse,Array,Heat,Battery,Pause,Precision};
class Rack {
public:
    static constexpr double radius=world::space::earth_semimajor_m+400000.;
    static constexpr double mu=398600.435507e9;
    static constexpr double capacity=30.*3600.;
    static constexpr std::int64_t inventory=8000000,heel=1000000;
    static Passage orbit(double seconds);
    Passage location()const{return orbit(time());}
    double time()const{return ticks*.25;}
    double charge()const{return batteryJ;}
    const auto& totals()const{return sum;}
    const auto& tanks()const{return pair;}
    bool pump()const{return run;}
    bool backward()const{return reverse;}
    bool heater()const{return regulate;}
    bool panels()const{return panel;}
    bool reserve()const{return battery;}
    bool paused()const{return held;}
    bool precision()const{return fine;}
    double offset()const{return (pair[1].water.kg()-pair[0].water.kg())*1.08/52.;}
    double heatError()const;
    double powerError()const;
    Power current()const{return draw(location().shadow);}
    void command(Key);
    void advance(double seconds);
    std::string save()const;
    static Rack load(const std::string&);
private:
    std::array<Vessel,2> pair{{{matter::Water::at(6000000,278.15),278.15},
                               {matter::Water::at(2000000,276.15),276.15,true}}};
    Counters sum;
    double batteryJ=capacity;
    std::uint64_t ticks{},carry{};
    bool run{},reverse{},regulate=true,panel=true,battery=true,held{},fine{};
    Power draw(bool shadow)const;
    void integrate(double dt,bool shadow);
    void check()const;
};
}
