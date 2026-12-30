#pragma once
#include "RunwayRain.hpp"
#include "Electric.hpp"
#include "Alternating.hpp"
#include "Radio.hpp"

namespace ge::physics::avionics {
using electric::Generator;
using electric::Supply;
using electric::solve;
Supply bus(const FixedWing& plane,bool transmitter);
struct Power {
    Supply dc;
    ac::Reading alternating;
    bool available{};
    double line_loss() const{return dc.lineLossW+alternating.lineLossW;}
    // Game estimate for heat retained inside an enabled instrument. Real
    // load only. The DC bus also runs unrelated services on AC aircraft.
    double device_heat() const{
        return available?.72*(alternating.hz>0.?alternating.realW:dc.loadW):0.;
    }
};
// A disconnected AC bus must never fall back to the simplified DC path.
enum class SupplyModel { installed, direct };
Power equipment(const FixedWing&,bool selected,bool acConnected=true,bool txEnabled=true,SupplyModel model=SupplyModel::installed);
struct Sweep {
    static constexpr int rays=65,gates=36;
    static constexpr double halfArc=60.;
    std::array<std::array<float,gates>,rays> echo{};
    Supply supply;
    ac::Reading alternating;
    radio::Carrier carrier;
    radio::Echo peakEcho;
    double km{},needle{},peak{},peakDelayUs{},time{},eta=-1.;
    int tilt{},gain{};
    bool powered{};
};
constexpr double round_trip(double metres){return 2.*metres/299792458.;}
// A level, heading-stabilized fan. Coordinates in local metres, heading clockwise from north.
Sweep scan(Supply supply,bool selected,math::Vec3 position,double heading,double seconds,
           double rangeKm,std::span<const Cloud> cells,double tiltDegrees=0.,double drive=1.);
double forecast(const FixedWing&,double seconds,const RunwayRain* strip=nullptr);
Sweep weather(const FixedWing& plane,bool selected,double seconds,double rangeKm,int tilt=0,int gain=0,bool acConnected=true,bool txEnabled=true,SupplyModel model=SupplyModel::installed,const RunwayRain* strip=nullptr);
std::array<Cloud,3> cells_at(double seconds);
}
