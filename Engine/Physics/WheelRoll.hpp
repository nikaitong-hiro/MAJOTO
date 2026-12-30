#pragma once
#include <cmath>
#include <numbers>

namespace ge::physics {
// Integrate ground travel at the simulation tick. Sample wheel angle independently
// of rendering frequency and without losing the relative phase of different radii.
struct WheelRoll {
    double metres{},yaw{},speed{};
    static constexpr double coastTime=1.1;
    void ground(double travel,double turnRadians,double dt){
        if(dt<=0.)return;
        metres+=travel;
        yaw+=turnRadians;
        speed=travel/dt;
    }
    void coast(double dt,double extension){
        if(dt<=0.)return;
        if(extension<=.02){speed=0.;return;}
        const double tau=extension<.99?.34:coastTime;
        const double loss=-std::expm1(-dt/tau);
        metres+=speed*tau*loss;
        speed-=speed*loss;
        if(std::abs(speed)<.0001)speed=0.;
    }
    double angle(double lateral,double radius)const{
        return std::remainder(metres-lateral*yaw,2.*std::numbers::pi*radius)/radius;
    }
    bool valid()const{
        return std::abs(metres)<1.e12 && std::abs(yaw)<1.e10 && std::abs(speed)<1.e5;
    }
};
}
