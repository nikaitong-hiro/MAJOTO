#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace ge::physics {
// Tick-aligned observation only. Grid traction, the load sent to the
// chassis, and the signed power delivered to translation are distinct.
// Body axes are right/up/aft. Wind points downstream in the vehicle frame.
struct WindPower {
    using V=math::Vec3;
    static constexpr unsigned rate=120;
    // Relative velocity of a solid with its horizontal translation already
    // included in the inlet. Skin only uses the two wall tangents.
    struct Body {
        double vertical{};
        V omega{};
        V at(V arm)const{return V{0.,vertical,0.}+math::cross(omega,arm);}
        double workRate(V force,V moment)const{return vertical*force.y+math::dot(omega,moment);}
    };
    struct Point {
        V wind{},velocity{},applied{};
        double pressure{},shear{},drag{},transverse{},longitudinalW{},lateralW{},dynamicPa{};
        bool directional{};
        Body motion{};
        V moment{};
        double verticalN{},beltW{},jointW{};
        double heaveW()const{return verticalN*motion.vertical;}
        double angularW()const{return math::dot(moment,motion.omega);}
        double rigidW()const{return power()+heaveW()+angularW();}
        double totalW()const{return rigidW()+beltW+jointW;}
        double power()const{return longitudinalW+lateralW;}
        double raw()const{return pressure+shear;}
    };
    struct View {
        Point last{};
        unsigned count{},valid{};
        double joules{},meanW{},meanN{};
        std::array<double,rate> history{},mechanical{};
        double rigidJ{},beltJ{},jointJ{};
    };
    static Point sample(V incoming,V chassis,V pressure,V shear,V applied,double rho){
        auto ok=[](V v){return std::isfinite(v.x)&&std::isfinite(v.z);};
        if(!ok(incoming)||!ok(chassis)||!ok(pressure)||!ok(shear)||!ok(applied)||
           !std::isfinite(rho)||rho<=0.)throw std::invalid_argument("horizontal wind power");
        incoming.y=chassis.y=applied.y=0.;
        Point p{};p.wind=incoming;p.velocity=chassis;p.applied=applied;
        p.longitudinalW=applied.z*chassis.z;p.lateralW=applied.x*chassis.x;
        double speed=std::hypot(incoming.x,incoming.z);
        p.dynamicPa=.5*rho*speed*speed;
        if(speed>=.08){
            p.directional=true;
            auto axis=incoming*(1./speed);
            p.pressure=axis.x*pressure.x+axis.z*pressure.z;
            p.shear=axis.x*shear.x+axis.z*shear.z;
            p.drag=math::dot(axis,applied);
            p.transverse=axis.z*applied.x-axis.x*applied.z;
        }
        if(!std::isfinite(p.dynamicPa)||!std::isfinite(p.power())||!std::isfinite(p.raw())||
           !std::isfinite(p.drag)||!std::isfinite(p.transverse))throw std::overflow_error("wind power overflow");
        return p;
    }
    // Signed power of the load applied to the chassis at the sampled
    // reference point. A track's generalized force acts on its relative
    // speed, in addition to the net rigid-body force and torque.
    static Point mechanical(Point p,Body body,double verticalN,V moment,
                            std::array<double,2> beltN,std::array<double,2> velocity,double jointW=0.){
        p.motion=body;p.moment=moment;p.verticalN=verticalN;p.jointW=jointW;
        p.beltW=beltN[0]*velocity[0]+beltN[1]*velocity[1];
        if(!std::isfinite(p.rigidW())||!std::isfinite(p.totalW()))
            throw std::invalid_argument("nonfinite rigid work");
        return p;
    }
    void clear(){points_.clear();head_=0;}
    void push(const Point& point){
        if(points_.size()<rate)points_.push_back(point);
        else points_[head_]=point;
        head_=(head_+1)%rate;
    }
    const Point& previous(unsigned lag=0)const{
        if(lag>=points_.size())throw std::out_of_range("wind history");
        return points_[(head_+rate-1-lag)%rate];
    }
    View read()const{
        View v{};v.count=unsigned(points_.size());
        if(!v.count)return v;
        v.last=previous();
        for(unsigned j=0;j<v.count;j++){
            const auto& p=previous(j);
            v.history[v.count-j-1]=p.power();
            v.joules+=p.power()/rate;
            v.mechanical[v.count-j-1]=p.totalW();
            v.rigidJ+=p.rigidW()/rate;
            v.beltJ+=p.beltW/rate;
            v.jointJ+=p.jointW/rate;
            if(p.directional){v.meanN+=p.drag;v.valid++;}
        }
        if(v.valid)v.meanN/=v.valid;
        v.meanW=v.joules*rate/v.count;
        return v;
    }
private:
    std::vector<Point> points_;
    unsigned head_{};
};
}
