#pragma once
#include "Core/Math.hpp"
#include "LocalWind.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <stdexcept>
#include <vector>

// Mobile solids, independent from the liquid inventory. SI units. The
// moisture variable describes the coating finish, not a second water source.
namespace ge::physics {
class BeltClay {
public:
    using Vec=math::Vec3;
    struct Node { double z,y; };
    struct Sample { Node point,tangent;double bend; };
    class Route {
        std::vector<Node> vertices;
        std::vector<double> lengths;
    public:
        explicit Route(std::span<const Node> path):vertices(path.begin(),path.end()),lengths{0.}{
            if(path.size()<3)throw std::invalid_argument("short tread path");
            vertices.push_back(path.front());
            for(size_t i=1;i<vertices.size();i++){
                auto a=vertices[i-1],b=vertices[i];
                double n=std::hypot(a.y-b.y,a.z-b.z);
                if(!(n>1.e-6&&n<100))throw std::invalid_argument("invalid tread span");
                lengths.push_back(lengths.back()+n);
            }
        }
        double length()const{return lengths.back();}
        double wrap(double s)const{
            double r=std::fmod(s,length());
            return r<0.?r+length():r;
        }
        Node position(double s)const{
            if(!std::isfinite(s))throw std::invalid_argument("invalid travel");
            const double r=wrap(s);
            const size_t j=std::min(lengths.size()-1,size_t(std::upper_bound(lengths.begin(),lengths.end(),r)-lengths.begin()));
            auto a=vertices[j-1],b=vertices[j];
            const auto t=(r-lengths[j-1])/(lengths[j]-lengths[j-1]);
            return {std::lerp(a.z,b.z,t),std::lerp(a.y,b.y,t)};
        }
        Sample at(double s)const{
            auto a=position(s-.095),b=position(s),c=position(s+.095);
            const double n=std::hypot(c.z-a.z,c.y-a.y);
            const double curvature=std::hypot(a.z+c.z-2*b.z,a.y+c.y-2*b.y)/(.095*.095);
            return {b,n>1.e-8?Node{(c.z-a.z)/n,(c.y-a.y)/n}:Node{1.,0.},std::min(4.,curvature)};
        }
    };
    static constexpr unsigned count=84; // Lagrangian samples, not a physical shoe count
    static constexpr double capacity=.000205; // m^3 per sample, game parameter
    struct Pad { double volume{},damp{},loosened{}; };
    struct Particle {
        Vec pos,velocity;
        double volume,damp,age;
        unsigned id;
    };
    struct Launch { Vec pos,velocity; };
    struct Ledger {double lifted{},ejected{},returned{},residue{};};
    struct Contact { unsigned index;double request; };
private:
    std::array<std::vector<Pad>,2> skin{};
    std::vector<Particle> air,marks;
    Ledger totals{};
    unsigned seed=1,cursor=0;
    double random(){
        seed=1664525u*seed+1013904223u;
        return double(seed>>8)/16777216.;
    }
public:
    const auto& pads(int side)const{return skin.at(side);}
    const auto& parcels()const{return air;}
    const auto& flecks()const{return marks;}
    const auto& ledger()const{return totals;}
    double attached(int side)const{
        double v=0.;for(auto& p:pads(side))v+=p.volume;
        return v;
    }
    double wetness(int side)const{
        double v=0.,wet=0.;
        for(auto& p:pads(side)){v+=p.volume;wet+=p.volume*p.damp;}
        return v>0.?wet/v:0.;
    }
    double airborne()const{
        double v=0.;for(auto& p:air)v+=p.volume;
        return v;
    }
    double error()const{
        return totals.lifted-attached(0)-attached(1)-airborne()-totals.returned-totals.residue;
    }
    static double station(const Route& loop,double travel,unsigned index){
        return loop.wrap(travel+index*(loop.length()/count));
    }
    static unsigned nearest(const Route& loop,double travel,double s){
        return unsigned(std::round(loop.wrap(s-travel)*count/loop.length()))%count;
    }
    // First ask for a volume, then accept only what the bed actually exports.
    Contact ask(const Route& loop,int side,double travel,double arc,double load,double sweep,double wet)const{
        if(!(load>=0.&&sweep>=0.&&wet>=0.&&wet<=1.)||!std::isfinite(load+sweep+arc+travel))
            throw std::invalid_argument("invalid coating contact");
        const auto id=nearest(loop,travel,arc);
        const auto& a=pads(side);
        const double available=capacity-(a.empty()?0.:a[id].volume);
        const double affinity=.33+.67*std::max(0.,1.-std::pow((wet-.62)*2.2,2.));
        const double uptake=-std::expm1(-4.4*sweep*std::min(1.8,load/34000.)*affinity);
        return {id,std::max(0.,available)*uptake};
    }
    void receive(int side,Contact c,double volume,double damp){
        auto& a=skin.at(side);
        if(c.index>=count||!(volume>=0.&&volume<=c.request+1.e-12&&damp>=0.&&damp<=1.))
            throw std::invalid_argument("invalid clay exchange");
        if(volume==0.)return;
        if(a.empty())a.resize(count);
        auto& p=a[c.index];
        if(volume+p.volume>capacity+1.e-12)throw std::invalid_argument("clay overflow");
        p.damp=(p.damp*p.volume+damp*volume)/(p.volume+volume);
        p.volume+=volume;totals.lifted+=volume;
    }
    // At a bend the required normal acceleration is v^2 times curvature.
    // Accumulate fractional release until a resolvable aggregate can detach.
    template<class Pose,class Wet>
    void turn(const Route& loop,int side,double travel,double speed,double dt,Pose pose,Wet wet){
        if(!(dt>0.&&dt<=1./30.)||!std::isfinite(travel+speed))throw std::invalid_argument("invalid clay motion");
        auto& a=skin.at(side);
        for(unsigned j=0;j<a.size();j++){
            auto& p=a[j];
            if(p.volume==0.)continue;
            const auto spot=loop.at(station(loop,travel,j));
            const double water=std::clamp(wet(spot),0.,1.);
            p.damp=std::lerp(p.damp,water>0.?1.:.08,-std::expm1(-dt*(water>0.?water*3.8:.041)));
            const double acceleration=speed*speed*spot.bend;
            const double excess=std::max(0.,acceleration-(12.+42.*p.damp));
            const double rate=.011*excess*(.34+.66*p.volume/capacity)*(1.+.8*water);
            p.loosened+=(p.volume-p.loosened)*(-std::expm1(-rate*dt));
            if(excess<=0.||p.loosened<.000009||air.size()>=1024)continue;
            double v=std::min(p.volume,p.loosened);
            if(p.volume-v<.000004)v=p.volume;
            const auto e=pose(spot,j,random());
            air.push_back({e.pos,e.velocity,v,p.damp,0.,seed});
            p.volume-=v;p.loosened=0.;
            totals.ejected+=v;
        }
    }
    template<class Floor,class Deposit,class Baffle>
    void fly(double dt,Vec wind,Floor floor,Deposit deposit,Baffle deflect,LocalWind local={}){
        if(!(dt>0.&&dt<=1./30.)||!std::isfinite(wind.x+wind.z))throw std::invalid_argument("invalid clay flight");
        size_t n=0;
        for(auto& p:marks){
            p.age+=dt;
            if(p.age<=12.)marks[n++]=p;
        }
        marks.resize(n);
        n=0;
        for(auto p:air){
            p.age+=dt;
            if(local){
                // Effective clump size is capped for aggregates represented by a single mark.
                const double d=std::min(.012,std::cbrt(1.909859317102744*p.volume)); // 6 V / pi
                p.velocity=LocalWind::entrain(p.velocity,local.at(p.pos),d,1650.,dt);
            }else{
                p.velocity.x+=(wind.x-p.velocity.x)*(.24*dt);
                p.velocity.z+=(wind.z-p.velocity.z)*(.24*dt);
            }
            const auto start=p.pos;
            p.pos=p.pos+p.velocity*dt;
            p.pos.y-=.5*9.81*dt*dt;
            p.velocity.y-=9.81*dt;
            deflect(start,p);
            if(p.pos.y>floor(p.pos.x,p.pos.z)&&p.age<4.){air[n++]=p;continue;}
            // Localise the first contact on the sampled surface.
            Vec lo=start,hi=p.pos;
            for(int k=0;k<6;k++){
                Vec mid=(lo+hi)*.5;
                if(mid.y>floor(mid.x,mid.z))lo=mid;else hi=mid;
            }
            p.pos=hi;p.age=0.;
            const auto v=deposit(hi.x,hi.z,p.volume);
            if(!(v>=0.&&v<=p.volume))throw std::logic_error("invalid ground return");
            totals.returned+=v;totals.residue+=p.volume-v;
            if(marks.size()<768)marks.push_back(p);else marks[cursor++%marks.size()]=p;
        }
        air.resize(n);
    }
    template<class Floor,class Deposit>
    void fly(double dt,Vec wind,Floor floor,Deposit deposit){
        fly(dt,wind,floor,deposit,[](Vec,Particle&){});
    }
};
}
