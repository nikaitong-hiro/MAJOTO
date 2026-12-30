#pragma once
#include "Core/Math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace ge::physics {
// Same static atmosphere as FixedWing, without pitot or instrument inversion.
struct AmbientAir {
    double density,sound;
    double kelvin=288.15,pressure=101325.,vapourPa=0.;
    static AmbientAir at(double altitude);
    // Local temperature and vapour partial pressure at a prescribed static
    // pressure. Approximate the gas mixture with constant gamma and dry-air mu.
    static AmbientAir mixture(double pascals,double temperature,double vapour=0.){
        if(!(pascals>0.&&pascals<=200000.&&temperature>=160.&&temperature<=360.
             &&vapour>=0.&&vapour<pascals))throw std::invalid_argument("invalid air mixture");
        const double rho=((pascals-vapour)/287.05287+vapour/461.5)/temperature;
        return {rho,std::sqrt(1.4*pascals/rho),temperature,pascals,vapour};
    }
    double viscosity()const{
        if(!(kelvin>=160.&&kelvin<=360.))throw std::invalid_argument("invalid gas temperature");
        const auto ratio=kelvin/273.15;
        return 1.716e-5*ratio*std::sqrt(ratio)*383.55/(kelvin+110.4);
    }
};

// Isotropic point body in a moving fluid. A zero area disables just drag.
// The reference area convention and the Cd curve must belong to the same body.
struct AirMotion {
    using Vec=math::Vec3;
    struct State {Vec p,v;};
    struct Profile {
        double areaPerMass; // m^2 / kg
        static constexpr std::array knots{0.,.65,.9,1.,1.2,2.,3.5,6.};
        std::array<double,knots.size()> cd;
        // An optional, authored Reynolds correction relative to the Mach curve.
        // The default preserves existing measured or already corrected curves.
        double characteristicM{};
        static constexpr std::array reynoldsKnots{1.e3,1.e5,1.e6,1.e7};
        std::array<double,4> relative{1.,1.,1.,1.};
        double correction(double re)const{
            if(!(re>=0.)||!std::isfinite(re))throw std::invalid_argument("invalid Reynolds number");
            if(!characteristicM)return 1.;
            if(re<=reynoldsKnots[0])return relative[0];
            for(size_t i=1;i<relative.size();++i)if(re<reynoldsKnots[i]){
                const auto left=reynoldsKnots[i-1];
                return std::lerp(relative[i-1],relative[i],std::log(re/left)/std::log(reynoldsKnots[i]/left));
            }
            return relative.back();
        }
        double coefficient(double mach)const{
            if(!(mach>=0.)||!std::isfinite(mach))throw std::invalid_argument("invalid Mach");
            for(size_t i=1;i<knots.size();++i)if(mach<knots[i])
                return std::lerp(cd[i-1],cd[i],(mach-knots[i-1])/(knots[i]-knots[i-1]));
            return cd.back();
        }
        void validate()const{
            if(!std::isfinite(areaPerMass)||areaPerMass<0.)throw std::invalid_argument("invalid area/mass");
            if(!(characteristicM>=0.)||!std::isfinite(characteristicM))throw std::invalid_argument("invalid reference length");
            for(double x:relative)if(!(x>=0.)||!std::isfinite(x))throw std::invalid_argument("invalid drag correction");
            for(double x:cd)if(!(x>=0.)||!std::isfinite(x))throw std::invalid_argument("invalid drag coefficient");
        }
    };
    struct Flow {AmbientAir air;Vec wind;};
    struct Load { Vec acceleration;double mach,dynamicPressure,coefficient,reynolds,dissipation; };
    // Two-sided sheet. Velocity at the panel centre includes angular motion.
    // Drag opposes the relative normal and in-plane velocities separately.
    struct Wrench {Vec force,torque;double dissipatedW;};
    static Wrench panel(Vec areaNormal,Vec arm,Vec centreVelocity,Vec omega,Flow flow,
                        double pressureCd,double frictionCd){
        const double area=math::length(areaNormal);
        if(!(area>0.)||!std::isfinite(area)||!(pressureCd>=0.)||!(frictionCd>=0.)||
           !std::isfinite(pressureCd+frictionCd)||!(flow.air.density>=0.)||!std::isfinite(flow.air.density))
            throw std::invalid_argument("invalid aero panel");
        const auto u=centreVelocity+math::cross(omega,arm)-flow.wind;
        if(!std::isfinite(math::length(u)))throw std::invalid_argument("invalid panel motion");
        const auto n=areaNormal*(1./area);
        const double vn=math::dot(u,n);
        const auto tangent=u-n*vn;
        const auto f=(n*(pressureCd*vn*std::abs(vn))+tangent*(frictionCd*math::length(tangent)))*(-.5*area*flow.air.density);
        return {f,math::cross(arm,f),-math::dot(f,u)};
    }
    static Load sample(const Profile& body,Vec velocity,Flow flow){
        body.validate();
        return sampleKnownProfile(body,velocity,flow);
    }
private:
    static Load sampleKnownProfile(const Profile& body,Vec velocity,Flow flow){
        const auto rel=velocity-flow.wind;
        const double speed=math::length(rel);
        if(!(flow.air.sound>0.)||!(flow.air.density>=0.)||!std::isfinite(flow.air.sound)
           ||!std::isfinite(flow.air.density)||!std::isfinite(speed))
            throw std::invalid_argument("invalid flow");
        const double mach=speed/flow.air.sound;
        const double re=body.characteristicM>0.?flow.air.density*speed*body.characteristicM/flow.air.viscosity():0.;
        const double cd=body.coefficient(mach)*body.correction(re);
        const double scale=.5*flow.air.density*speed;
        const auto a=rel*(-scale*body.areaPerMass*cd);
        if(!std::isfinite(math::length(a))||!std::isfinite(scale*speed)||!std::isfinite(math::dot(a,rel)))
            throw std::invalid_argument("aerodynamic load overflow");
        return {a,mach,scale*speed,cd,re,-math::dot(a,rel)};
    }
public:
    // Optional scalar integral of |a_drag| dt (m/s), independent of gravity
    // and other forces. It is NOT a difference between two ground speeds.
    // One bounded substep. Re-evaluate local weather and the other forces at
    // all RK stages. The caller sweeps contacts and chooses a spatial budget.
    struct Audit {double work{},loss{};Vec impulse{};}; // J/kg in world frame, J/kg relative heat, m/s
    template<class Field,class Force>
    static State step(const Profile& body,State initial,double time,double dt,Field field,Force other,double* dragIntegral=nullptr,Audit* audit=nullptr){
        if(!std::isfinite(time)||!(dt>=0.&&dt<=.1))throw std::invalid_argument("invalid air motion step");
        body.validate();
        auto slope=[&](State state,double t,double& drag,Audit& out){
            const auto load=sampleKnownProfile(body,state.v,field(state.p,t));
            if(dragIntegral)drag=math::length(load.acceleration);
            if(audit)out={math::dot(load.acceleration,state.v),load.dissipation,load.acceleration};
            return State{state.v,other(state,t)+load.acceleration};
        };
        auto shifted=[&](const State& k,double t){
            return State{initial.p+k.p*t,initial.v+k.v*t};
        };
        double wa{},wb{},wc{},wd{};Audit aa{},ab{},ac{},ad{};
        const auto a=slope(initial,time,wa,aa);
        const auto b=slope(shifted(a,dt*.5),time+dt*.5,wb,ab);
        const auto c=slope(shifted(b,dt*.5),time+dt*.5,wc,ac);
        const auto d=slope(shifted(c,dt),time+dt,wd,ad);
        if(audit)*audit={(aa.work+2.*(ab.work+ac.work)+ad.work)*dt/6.,
                         (aa.loss+2.*(ab.loss+ac.loss)+ad.loss)*dt/6.,
                         (aa.impulse+(ab.impulse+ac.impulse)*2.+ad.impulse)*(dt/6.)};
        if(dragIntegral)*dragIntegral=(wa+2.*(wb+wc)+wd)*(dt/6.);
        return shifted({a.p+(b.p+c.p)*2.+d.p,a.v+(b.v+c.v)*2.+d.v},dt/6.);
    }
};
}
