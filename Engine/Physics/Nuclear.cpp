#include "Physics/Nuclear.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace ge::physics::nuclear {
namespace {
constexpr double ln2=std::numbers::ln2_v<double>;
constexpr double delayed_rate=.35;
constexpr double detector_half_width=.4;

bool nonnegative(double value){return std::isfinite(value) && value>=0;}

void validate(Inventory stock){
    if(!nonnegative(stock.parent) || !nonnegative(stock.daughter) || !nonnegative(stock.stable) ||
       !std::isfinite(stock.parent+stock.daughter+stock.stable))
        throw std::invalid_argument("invalid isotope inventory");
}

void validate(Energy energy){
    if(!nonnegative(energy.delayed) || !nonnegative(energy.heat) || !nonnegative(energy.generated) ||
       !nonnegative(energy.rejected) || !nonnegative(energy.supplied))
        throw std::invalid_argument("invalid energy inventory");
}

void validate(Settings settings,Mode mode){
    if(!(settings.distance>=2 && settings.distance<=12) || (mode!=Mode::realtime && mode!=Mode::precision))
        throw std::invalid_argument("invalid nuclear trial settings");
}

double exponential_mean(double x){return x==0?1.:-std::expm1(-x)/x;}

double remaining_daughter(double a,double b){
    if(std::isinf(b)) return 0;
    if(std::isinf(a)) return std::exp(-b);
    return (a*std::exp(-std::min(a,b)))*exponential_mean(std::abs(a-b));
}

double new_stable_fraction(double a,double b,double removed,double daughter){
    if(a==0 || b==0) return 0;
    if(a>=.125 || b>=.125) return std::clamp(removed-daughter,0.,removed);
    // Integrate the two short exponential waiting times over their shared time window.
    double series=.5,polynomial=1,b_power=1,coefficient=.5;
    for(int n=1;n<=12;++n){
        b_power*=b;
        polynomial=a*polynomial+b_power;
        coefficient/=-double(n+2);
        series+=coefficient*polynomial;
    }
    return (series*a)*b;
}

struct ThermalRates {
    double supplied,release,useful;
};

ThermalRates thermal(Settings settings){
    return {settings.online?(settings.cooling?100.:18.):0.,settings.cooling?1.6:.65,
        settings.cooling?.42:0.};
}

double integral(double rate,double seconds){return -std::expm1(-rate*seconds)/rate;}

double inverse_square(double radius){return 1./(radius*radius);}

double detector_response(double distance,Mode mode){
    if(mode==Mode::realtime) return inverse_square(distance);
    const double offset=detector_half_width*std::sqrt(.6);
    return (4./9.)*inverse_square(distance)+(5./18.)*(inverse_square(distance-offset)+inverse_square(distance+offset));
}
}

Inventory evolve(Inventory stock,double seconds,double half_a,double half_b){
    validate(stock);
    if(!nonnegative(seconds) || !(half_a>0 && std::isfinite(half_a)) || !(half_b>0 && std::isfinite(half_b)))
        throw std::invalid_argument("invalid decay interval or half-life");
    if(seconds==0) return stock;
    const double a=ln2*(seconds/half_a),b=ln2*(seconds/half_b);
    const double daughter=remaining_daughter(a,b),removed=-std::expm1(-a);
    return {stock.parent*std::exp(-a),stock.daughter*std::exp(-b)+stock.parent*daughter,
        stock.stable+stock.daughter*(-std::expm1(-b))+stock.parent*new_stable_fraction(a,b,removed,daughter)};
}

void advance(Energy& energy,Settings settings,double seconds,Mode mode){
    validate(energy);
    validate(settings,mode);
    if(!nonnegative(seconds)) throw std::invalid_argument("invalid thermal interval");
    if(seconds==0) return;
    const auto rates=thermal(settings);
    const double delayed_input=.16*rates.supplied,prompt_input=rates.supplied-delayed_input;
    const double d_integral=integral(delayed_rate,seconds),h_integral=integral(rates.release,seconds);
    const double cross=std::exp(-delayed_rate*seconds)*integral(rates.release-delayed_rate,seconds);
    const double transferred=energy.delayed*(delayed_rate*d_integral)+delayed_input*(seconds-d_integral);
    auto next=energy;
    next.delayed=energy.delayed*std::exp(-delayed_rate*seconds)+delayed_input*d_integral;
    next.heat=energy.heat*std::exp(-rates.release*seconds)+prompt_input*h_integral+
        (energy.delayed*delayed_rate)*cross+delayed_input*(h_integral-cross);
    const double discharged=std::max(0.,(energy.heat-next.heat)+prompt_input*seconds+transferred);
    const double output=rates.useful*discharged;
    next.generated+=output;
    next.rejected+=discharged-output;
    next.supplied+=rates.supplied*seconds;
    validate(next);
    energy=next;
}

Output measure(Inventory stock,Energy energy,Settings settings,Mode mode){
    validate(stock);
    validate(energy);
    validate(settings,mode);
    const auto rates=thermal(settings);
    const double activity=(ln2/parent_half)*stock.parent+(ln2/daughter_half)*stock.daughter;
    const double transmission=settings.shield?std::exp(-2.*ln2):1.;
    return {activity,activity*transmission*detector_response(settings.distance,mode),
        (rates.useful*rates.release)*energy.heat,delayed_rate*energy.delayed};
}

double balance(Energy energy){
    validate(energy);
    return ((energy.supplied-energy.generated)-energy.rejected)-energy.delayed-energy.heat;
}
}
