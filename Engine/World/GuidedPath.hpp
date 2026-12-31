#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace ge::world {
// Open polyline parametrised by metres. Heading zero looks down -Z.
// Use the previous and next non-vertical headings through a shaft, including
// at the +/- pi seam. Samples at the two end stops have defined directions.
class GuidedPath {
    using Point=math::Vec3;
    static constexpr double turn=2*std::numbers::pi;
    struct Knot {Point point;double distance,heading;};
    std::vector<Knot> keys_;
    std::size_t leg(double at)const{
        if(keys_.size()<2||!std::isfinite(at))throw std::invalid_argument("Invalid path sample");
        auto it=std::upper_bound(keys_.begin()+1,keys_.end()-1,at,
            [](double value,const Knot& k){return value<k.distance;});
        return std::size_t(it-keys_.begin()-1);
    }
    double fraction(std::size_t i,double at)const{
        return std::clamp((at-keys_[i].distance)/(keys_[i+1].distance-keys_[i].distance),0.,1.);
    }
public:
    struct Sample {Point position;double yaw,pitch;}; // radians
    GuidedPath(std::span<const Point> vertices,double fallbackYaw=0.){
        if(vertices.size()<2||!std::isfinite(fallbackYaw))throw std::invalid_argument("Incomplete path");
        keys_.reserve(vertices.size());
        double sum=0.;
        for(auto p:vertices){
            if(!keys_.empty()){
                double next=sum+math::length(p-keys_.back().point);
                if(!std::isfinite(next)||next-sum<1.e-7)throw std::invalid_argument("Invalid path segment");
                sum=next;
            }
            keys_.push_back({p,sum,fallbackYaw});
        }
        std::size_t prev=0;bool known=false;
        for(std::size_t i=0;i<keys_.size();++i){
            auto d=vertices[std::min(i+1,vertices.size()-1)]-vertices[i?i-1:0];
            if(std::hypot(d.x,d.z)<.008)continue;
            double heading=std::atan2(d.x,-d.z);
            if(known){
                double change=std::remainder(heading-keys_[prev].heading,turn);
                for(auto j=prev+1;j<i;++j){
                    double u=(keys_[j].distance-keys_[prev].distance)/(keys_[i].distance-keys_[prev].distance);
                    keys_[j].heading=keys_[prev].heading+change*(u*u*(3.-2.*u));
                }
            }else for(std::size_t j=0;j<i;++j)keys_[j].heading=heading;
            keys_[i].heading=heading;prev=i;known=true;
        }
        for(auto j=prev+1;j<keys_.size();++j)keys_[j].heading=keys_[prev].heading;
    }
    double length()const{return keys_.back().distance;}
    Point position(double at)const{
        auto i=leg(at);
        auto a=keys_[i].point,b=keys_[i+1].point;
        return a+(b-a)*fraction(i,at);
    }
    Sample sample(double at,double lookAhead=0.)const{
        if(!std::isfinite(at)||!std::isfinite(lookAhead))throw std::invalid_argument("Invalid path distance");
        at=std::clamp(at,0.,length());
        const auto i=leg(at);
        double yaw=keys_[i].heading+fraction(i,at)*std::remainder(keys_[i+1].heading-keys_[i].heading,turn);
        double focus=std::clamp(at+lookAhead,0.,length());
        auto dir=position(focus+.229)-position(focus-.157);
        return {position(at),std::remainder(yaw,turn),std::atan2(dir.y,std::hypot(dir.x,dir.z))};
    }
    // Sweep each crossed segment separately. Do not cut a bend with a chord.
    template<class Clear> bool clear(double from,double to,Clear allowed)const{
        if(!std::isfinite(from)||!std::isfinite(to))throw std::invalid_argument("Invalid path sweep");
        from=std::clamp(from,0.,length());to=std::clamp(to,0.,length());
        if(from==to)return true;
        auto a=position(from);
        auto visit=[&](Point p){if(!allowed(a,p))return false;a=p;return true;};
        if(to>from){
            for(auto i=leg(from)+1;keys_[i].distance<to;++i)if(!visit(keys_[i].point))return false;
        }else{
            for(auto i=leg(from);keys_[i].distance>to;--i)
                if(keys_[i].distance<from&&!visit(keys_[i].point))return false;
        }
        return visit(position(to));
    }
};
}
