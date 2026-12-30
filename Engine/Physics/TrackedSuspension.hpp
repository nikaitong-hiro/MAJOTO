#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace ge::physics {
// SI units, local +x right, -z forward. Static sag is included in the rest mesh.
// Linearised vertical and angular dynamics with unilateral wheel contact.
template<std::size_t N>
struct TrackedSuspension {
    struct Profile {
        std::array<double,N> z, damping;
        double halfGauge, mass, height, pitchInertia, rollInertia;
        double stiffness, droop, bump;
        constexpr double centre() const {
            double sum=0;
            for(double a:z)sum+=a;
            return sum/N;
        }
    };
    using Samples=std::array<double,N*2>;
    Samples stroke{},load{},previous{};
    // Last substep. loadDelta is already contained in load and is never a
    // second force applied to the body. Free wheels cannot pull the road.
    Samples loadDelta{},contactGap{},unconstrained{};
    std::array<double,2> travel{};
    double heave{},pitch{},roll{},verticalRate{},pitchRate{},rollRate{};
    // SI vertical force (+up) and generalized moments (+nose up, +right down).
    // Caller includes the moment of traction reacting against the applied force.
    struct External {
        double lift,nose,bank;
        // Positive generalized force acts toward increasing wheel stroke.
        // The rigid contribution from that same load is included above.
        Samples joint{};
    };
    struct Contact {double normal,change;};
    static Contact support(const Profile& p,double gap,double spring,double joint){
        if(gap < -p.droop)return {};
        const double base=std::max(0.,spring);
        // When the bump stop locks the stroke, the load follows the hull.
        if(gap>=p.bump||joint==0.)return {base,0.};
        const double actual=std::max(0.,spring-joint);
        return {actual,actual-base};
    }
    // Feed one terrain sample per wheel at the end of each fixed driving tick.
    void advance(const Profile& p,double dt,const Samples& ground,double ds,double yaw,
                 double forwardAccel,double lateralAccel,External external={}){
        if(dt<=0)return;
        for(int side=0;side<2;++side)
            travel[side]+=ds-(side?1.:-1.)*p.halfGauge*yaw;
        const int steps=std::max(1,int(std::ceil(dt*240.)));
        const double substep=dt/steps,preload=p.mass*9.81/(2*N);
        for(int n=1;n<=steps;++n){
            double lift=external.lift;
            double nose=p.mass*p.height*forwardAccel+external.nose;
            double bank=-p.mass*p.height*lateralAccel+external.bank;
            for(std::size_t i=0;i<2*N;++i){
                const double x=i<N?-p.halfGauge:p.halfGauge,z=p.z[i%N]-p.centre();
                const double surface=std::lerp(previous[i],ground[i],double(n)/steps);
                const double gap=surface-heave+pitch*z+roll*x;
                const double rate=(ground[i]-previous[i])/dt-verticalRate+pitchRate*z+rollRate*x;
                const double stop=std::max(0.,gap-.8*p.bump);
                // Progressive bump stop. A wheel at full extension cannot pull the ground.
                const double spring=preload+p.stiffness*(gap+55.*stop*stop)
                                   +p.damping[i%N]*std::clamp(rate,-3.,3.);
                const auto contact=support(p,gap,spring,external.joint[i]);
                contactGap[i]=gap;unconstrained[i]=spring;
                load[i]=contact.normal;loadDelta[i]=contact.change;
                const double delta=load[i]-preload;
                lift+=delta;nose-=delta*z;bank-=delta*x;
            }
            verticalRate+=substep*lift/p.mass;
            pitchRate+=substep*nose/p.pitchInertia;
            rollRate+=substep*bank/p.rollInertia;
            heave+=substep*verticalRate;pitch+=substep*pitchRate;roll+=substep*rollRate;
        }
        previous=ground;
        for(std::size_t i=0;i<2*N;++i){
            const double x=i<N?-p.halfGauge:p.halfGauge,z=p.z[i%N]-p.centre();
            stroke[i]=std::clamp(ground[i]-heave+pitch*z+roll*x,-p.droop,p.bump);
        }
    }
};
}
